// S40.06 rofs implementation (model only, demo, deterministic).
// No OS/filesystem calls, no mounting, no device access, no physical output.
#include "lumen/rofs/rofs.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::rofs {
namespace {

constexpr std::size_t kHistoryCap = 64;
constexpr double kMiBPerTbw = 1048576.0; // modelled TBW unit

std::string lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    return lower(hay).find(lower(needle)) != std::string::npos;
}
bool noControl(std::string_view s) {
    for (unsigned char c : s) if (c < 0x20 || c == 0x7f) return false;
    return true;
}
bool slugOk(std::string_view s, std::size_t maxLen, bool underscore) {
    if (s.empty() || s.size() > maxLen) return false;
    auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    if (!alnum(s.front())) return false;
    for (char c : s) {
        if (alnum(c) || c == '-') continue;
        if (underscore && c == '_') continue;
        return false;
    }
    return true;
}
double quantize(double v, double step) { return std::round(v / step) * step; }
void normalize(Profile& p) {
    p.enduranceTbw = quantize(p.enduranceTbw, 0.1);
    p.wearLevelPercent = quantize(p.wearLevelPercent, 0.001);
}
std::string fmt3(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return buf;
}
std::string fmt1(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", v);
    return buf;
}

std::string escapeField(std::string_view s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '%': out += "%25"; break;
            case '|': out += "%7C"; break;
            case ',': out += "%2C"; break;
            case ':': out += "%3A"; break;
            case '\n': out += "%0A"; break;
            case '\r': out += "%0D"; break;
            default: out += c;
        }
    }
    return out;
}
std::optional<std::string> unescapeField(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return std::nullopt;
        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        const int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out += static_cast<char>(hi * 16 + lo);
        i += 2;
    }
    return out;
}
std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = s.find(sep, start);
        if (pos == std::string_view::npos) { parts.push_back(s.substr(start)); break; }
        parts.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}
std::optional<std::vector<std::string>> parseList(std::string_view s) {
    std::vector<std::string> out;
    if (s == "-") return out;
    if (s.empty()) return std::nullopt;
    for (std::string_view item : split(s, ',')) {
        auto v = unescapeField(item);
        if (!v || v->empty()) return std::nullopt;
        out.push_back(*v);
    }
    return out;
}
std::string joinList(const std::vector<std::string>& items) {
    if (items.empty()) return "-";
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i) out += ',';
        out += escapeField(items[i]);
    }
    return out;
}
std::optional<long long> parseInt(std::string_view s) {
    if (s.empty()) return std::nullopt;
    long long v = 0;
    bool neg = false;
    std::size_t i = 0;
    if (s[0] == '-') { neg = true; i = 1; if (s.size() == 1) return std::nullopt; }
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return std::nullopt;
        v = v * 10 + (s[i] - '0');
        if (v > 100000000LL) return std::nullopt;
    }
    return neg ? -v : v;
}
std::optional<double> parseDouble(std::string_view s) {
    // Strict deterministic form: -?digits(.digits)?  (codec writes %.3f/%.1f)
    if (s.empty()) return std::nullopt;
    std::size_t i = 0;
    bool neg = false;
    if (s[0] == '-') { neg = true; i = 1; }
    double v = 0.0;
    bool anyDigit = false;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
        v = v * 10.0 + (s[i] - '0');
        anyDigit = true;
        if (v > 1e6) return std::nullopt;
    }
    if (!anyDigit) return std::nullopt;
    if (i < s.size()) {
        if (s[i] != '.') return std::nullopt;
        ++i;
        double scale = 0.1;
        bool fracDigit = false;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
            v += (s[i] - '0') * scale;
            scale *= 0.1;
            fracDigit = true;
        }
        if (!fracDigit) return std::nullopt;
    }
    if (i != s.size()) return std::nullopt;
    return neg ? -v : v;
}
std::uint32_t fnv1a(std::string_view s) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}
std::string checksumLine(std::string_view body) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "checksum=%08x\n", fnv1a(body));
    return buf;
}
std::string csvField(std::string_view s) {
    if (s.find_first_of(",\"\n") == std::string_view::npos) return std::string(s);
    std::string out = "\"";
    for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
    out += '"';
    return out;
}
std::string mdField(std::string_view s) {
    std::string out;
    for (char c : s) { if (c == '|') out += "\\|"; else out += c; }
    return out;
}
bool hasAccess(const Profile& p, PathAccess access) {
    return std::any_of(p.paths.begin(), p.paths.end(),
                       [&](const PathRule& r) { return r.access == access; });
}

} // namespace

std::string mediumName(Medium medium) {
    switch (medium) {
        case Medium::SdCard: return "sd-card";
        case Medium::Emmc: return "emmc";
        case Medium::UsbSsd: return "usb-ssd";
        case Medium::Nvme: return "nvme";
        case Medium::RamDisk: return "ram-disk";
    }
    return "sd-card";
}
std::optional<Medium> parseMedium(std::string_view text) {
    static const Medium all[] = {Medium::SdCard, Medium::Emmc, Medium::UsbSsd,
                                 Medium::Nvme, Medium::RamDisk};
    for (Medium m : all) if (mediumName(m) == text) return m;
    return std::nullopt;
}
std::string mountModeName(MountMode mode) {
    switch (mode) {
        case MountMode::ReadOnly: return "read-only";
        case MountMode::Overlay: return "overlay";
        case MountMode::ReadWrite: return "read-write";
        case MountMode::Ephemeral: return "ephemeral";
    }
    return "overlay";
}
std::optional<MountMode> parseMountMode(std::string_view text) {
    static const MountMode all[] = {MountMode::ReadOnly, MountMode::Overlay,
                                    MountMode::ReadWrite, MountMode::Ephemeral};
    for (MountMode m : all) if (mountModeName(m) == text) return m;
    return std::nullopt;
}
std::string overlayKindName(OverlayKind kind) {
    switch (kind) {
        case OverlayKind::None: return "none";
        case OverlayKind::TmpfsUpper: return "tmpfs-upper";
        case OverlayKind::PersistentUpper: return "persistent-upper";
    }
    return "none";
}
std::optional<OverlayKind> parseOverlayKind(std::string_view text) {
    static const OverlayKind all[] = {OverlayKind::None, OverlayKind::TmpfsUpper,
                                      OverlayKind::PersistentUpper};
    for (OverlayKind k : all) if (overlayKindName(k) == text) return k;
    return std::nullopt;
}
std::string syncPolicyName(SyncPolicy policy) {
    switch (policy) {
        case SyncPolicy::Never: return "never";
        case SyncPolicy::OnCommit: return "on-commit";
        case SyncPolicy::Periodic: return "periodic";
        case SyncPolicy::FsyncEach: return "fsync-each";
    }
    return "on-commit";
}
std::optional<SyncPolicy> parseSyncPolicy(std::string_view text) {
    static const SyncPolicy all[] = {SyncPolicy::Never, SyncPolicy::OnCommit,
                                     SyncPolicy::Periodic, SyncPolicy::FsyncEach};
    for (SyncPolicy p : all) if (syncPolicyName(p) == text) return p;
    return std::nullopt;
}
std::string recoveryModeName(RecoveryMode mode) {
    switch (mode) {
        case RecoveryMode::JournalReplay: return "journal-replay";
        case RecoveryMode::FsckCheck: return "fsck-check";
        case RecoveryMode::SnapshotRollback: return "snapshot-rollback";
        case RecoveryMode::Manual: return "manual";
    }
    return "journal-replay";
}
std::optional<RecoveryMode> parseRecoveryMode(std::string_view text) {
    static const RecoveryMode all[] = {RecoveryMode::JournalReplay, RecoveryMode::FsckCheck,
                                       RecoveryMode::SnapshotRollback, RecoveryMode::Manual};
    for (RecoveryMode m : all) if (recoveryModeName(m) == text) return m;
    return std::nullopt;
}
std::string recoveryStateName(RecoveryState state) {
    switch (state) {
        case RecoveryState::Clean: return "clean";
        case RecoveryState::Dirty: return "dirty";
        case RecoveryState::Recovered: return "recovered";
        case RecoveryState::Failed: return "failed";
        case RecoveryState::Unknown: return "unknown";
    }
    return "unknown";
}
std::optional<RecoveryState> parseRecoveryState(std::string_view text) {
    static const RecoveryState all[] = {RecoveryState::Clean, RecoveryState::Dirty,
                                        RecoveryState::Recovered, RecoveryState::Failed,
                                        RecoveryState::Unknown};
    for (RecoveryState s : all) if (recoveryStateName(s) == text) return s;
    return std::nullopt;
}
std::string pathAccessName(PathAccess access) {
    switch (access) {
        case PathAccess::ReadOnly: return "read-only";
        case PathAccess::Writable: return "writable";
        case PathAccess::Ephemeral: return "ephemeral";
        case PathAccess::Forbidden: return "forbidden";
    }
    return "read-only";
}
std::optional<PathAccess> parsePathAccess(std::string_view text) {
    static const PathAccess all[] = {PathAccess::ReadOnly, PathAccess::Writable,
                                     PathAccess::Ephemeral, PathAccess::Forbidden};
    for (PathAccess a : all) if (pathAccessName(a) == text) return a;
    return std::nullopt;
}
std::string wearStatusName(WearStatus status) {
    switch (status) {
        case WearStatus::Unknown: return "unknown";
        case WearStatus::Ok: return "ok";
        case WearStatus::Warn: return "warn";
        case WearStatus::Critical: return "critical";
        case WearStatus::Exhausted: return "exhausted";
    }
    return "unknown";
}
std::string journalKindName(JournalKind kind) {
    switch (kind) {
        case JournalKind::Boot: return "boot";
        case JournalKind::Checkpoint: return "checkpoint";
        case JournalKind::Commit: return "commit";
        case JournalKind::PowerLoss: return "power-loss";
        case JournalKind::RecoveryCheck: return "recovery-check";
        case JournalKind::Rollback: return "rollback";
        case JournalKind::CleanShutdown: return "clean-shutdown";
    }
    return "boot";
}
std::optional<JournalKind> parseJournalKind(std::string_view text) {
    static const JournalKind all[] = {
        JournalKind::Boot, JournalKind::Checkpoint, JournalKind::Commit,
        JournalKind::PowerLoss, JournalKind::RecoveryCheck, JournalKind::Rollback,
        JournalKind::CleanShutdown};
    for (JournalKind k : all) if (journalKindName(k) == text) return k;
    return std::nullopt;
}
std::string issueCodeName(IssueCode code) {
    switch (code) {
        case IssueCode::BadId: return "bad-id";
        case IssueCode::BadName: return "bad-name";
        case IssueCode::BadDescription: return "bad-description";
        case IssueCode::BadTag: return "bad-tag";
        case IssueCode::DuplicateTag: return "duplicate-tag";
        case IssueCode::TooManyTags: return "too-many-tags";
        case IssueCode::NoPaths: return "no-paths";
        case IssueCode::TooManyPaths: return "too-many-paths";
        case IssueCode::BadPath: return "bad-path";
        case IssueCode::DuplicatePath: return "duplicate-path";
        case IssueCode::BadQuota: return "bad-quota";
        case IssueCode::ReadOnlyQuota: return "read-only-quota";
        case IssueCode::ForbiddenQuota: return "forbidden-quota";
        case IssueCode::CapacityOutOfRange: return "capacity-out-of-range";
        case IssueCode::EnduranceOutOfRange: return "endurance-out-of-range";
        case IssueCode::DailyWriteOutOfRange: return "daily-write-out-of-range";
        case IssueCode::WearOutOfRange: return "wear-out-of-range";
        case IssueCode::ReservedOutOfRange: return "reserved-out-of-range";
        case IssueCode::OverlayQuotaOutOfRange: return "overlay-quota-out-of-range";
        case IssueCode::OverlayQuotaExceedsCapacity: return "overlay-quota-exceeds-capacity";
        case IssueCode::JournalSizeOutOfRange: return "journal-size-out-of-range";
        case IssueCode::CheckpointOutOfRange: return "checkpoint-out-of-range";
        case IssueCode::BootChecksOutOfRange: return "boot-checks-out-of-range";
        case IssueCode::CounterOutOfRange: return "counter-out-of-range";
        case IssueCode::DayOutOfRange: return "day-out-of-range";
        case IssueCode::UsageOutOfRange: return "usage-out-of-range";
        case IssueCode::BuiltinNotTemplate: return "builtin-not-template";
        case IssueCode::DuplicateId: return "duplicate-id";
        case IssueCode::ReadOnlyPersistentWrite: return "read-only-persistent-write";
        case IssueCode::ReadOnlyPersistentOverlay: return "read-only-persistent-overlay";
        case IssueCode::OverlayMissing: return "overlay-missing";
        case IssueCode::OverlayQuotaMissing: return "overlay-quota-missing";
        case IssueCode::ReadWriteOverlay: return "read-write-overlay";
        case IssueCode::EphemeralPersistentWrite: return "ephemeral-persistent-write";
        case IssueCode::JournalMissing: return "journal-missing";
        case IssueCode::CheckpointMissing: return "checkpoint-missing";
        case IssueCode::RamDiskEndurance: return "ram-disk-endurance";
        case IssueCode::RamDiskWear: return "ram-disk-wear";
    }
    return "bad-id";
}

bool validModelPath(std::string_view path) {
    if (path.empty() || path.size() > 128 || path.front() != '/' || !noControl(path))
        return false;
    if (path == "/") return true;
    if (path.back() == '/') return false;
    for (std::string_view seg : split(path.substr(1), '/')) {
        if (seg.empty() || seg == "." || seg == "..") return false;
        for (char c : seg) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
            if (!ok) return false;
        }
    }
    return true;
}

std::vector<Issue> validateProfile(const Profile& p) {
    std::vector<Issue> issues;
    auto add = [&](IssueCode code, const char* field, const char* message) {
        issues.push_back({code, field, message});
    };
    if (!slugOk(p.id, 64, true)) add(IssueCode::BadId, "id", "id must be a slug");
    if (p.name.empty() || p.name.size() > 80 || !noControl(p.name))
        add(IssueCode::BadName, "name", "name must be 1..80 chars, no control chars");
    if (p.description.size() > 240 || !noControl(p.description))
        add(IssueCode::BadDescription, "description", "description must be <=240 chars");
    if (p.tags.size() > 16) add(IssueCode::TooManyTags, "tags", "at most 16 tags");
    {
        std::set<std::string> seen;
        for (const std::string& tag : p.tags) {
            if (!slugOk(tag, 32, false)) add(IssueCode::BadTag, "tags", "tag must be a slug");
            if (!seen.insert(tag).second)
                add(IssueCode::DuplicateTag, "tags", "duplicate tag");
        }
    }
    if (p.paths.empty()) add(IssueCode::NoPaths, "paths", "at least one path rule");
    if (p.paths.size() > 32) add(IssueCode::TooManyPaths, "paths", "at most 32 path rules");
    {
        std::set<std::string> seen;
        for (const PathRule& rule : p.paths) {
            if (!validModelPath(rule.path))
                add(IssueCode::BadPath, "paths", "path must be an absolute model path");
            if (!seen.insert(rule.path).second)
                add(IssueCode::DuplicatePath, "paths", "duplicate path");
            if (rule.quotaMiB < 0 || rule.quotaMiB > 1048576)
                add(IssueCode::BadQuota, "paths", "quota out of range");
            if (rule.access == PathAccess::ReadOnly && rule.quotaMiB != 0)
                add(IssueCode::ReadOnlyQuota, "paths", "read-only path quota must be 0");
            if (rule.access == PathAccess::Forbidden && rule.quotaMiB != 0)
                add(IssueCode::ForbiddenQuota, "paths", "forbidden path quota must be 0");
        }
    }
    if (p.capacityGiB < 1 || p.capacityGiB > 4096)
        add(IssueCode::CapacityOutOfRange, "capacityGiB", "capacity out of range");
    if (!std::isfinite(p.enduranceTbw) || p.enduranceTbw < 0.0 || p.enduranceTbw > 10000.0)
        add(IssueCode::EnduranceOutOfRange, "enduranceTbw", "endurance out of range");
    if (p.dailyWriteMiB < 0 || p.dailyWriteMiB > 1048576)
        add(IssueCode::DailyWriteOutOfRange, "dailyWriteMiB", "daily write out of range");
    if (!std::isfinite(p.wearLevelPercent) || p.wearLevelPercent < 0.0 ||
        p.wearLevelPercent > 100.0)
        add(IssueCode::WearOutOfRange, "wearLevelPercent", "wear out of range");
    if (p.reservedPercent < 0 || p.reservedPercent > 50)
        add(IssueCode::ReservedOutOfRange, "reservedPercent", "reserved out of range");
    if (p.overlayQuotaMiB < 0 || p.overlayQuotaMiB > 1048576)
        add(IssueCode::OverlayQuotaOutOfRange, "overlayQuotaMiB", "overlay quota range");
    if (p.capacityGiB >= 1 && p.overlayQuotaMiB > p.capacityGiB * 1024)
        add(IssueCode::OverlayQuotaExceedsCapacity, "overlayQuotaMiB",
            "overlay quota exceeds capacity");
    if (p.journalSizeMiB < 0 || p.journalSizeMiB > 65536)
        add(IssueCode::JournalSizeOutOfRange, "journalSizeMiB", "journal size range");
    if (p.checkpointIntervalMin < 0 || p.checkpointIntervalMin > 1440)
        add(IssueCode::CheckpointOutOfRange, "checkpointIntervalMin", "checkpoint range");
    if (p.maxBootChecks < 0 || p.maxBootChecks > 32)
        add(IssueCode::BootChecksOutOfRange, "maxBootChecks", "boot checks range");
    if (p.powerLossCount < 0 || p.powerLossCount > 1000000 ||
        p.bootCount < 0 || p.bootCount > 1000000)
        add(IssueCode::CounterOutOfRange, "counters", "counter out of range");
    if (p.updatedDay < 0 || p.updatedDay > 100000)
        add(IssueCode::DayOutOfRange, "updatedDay", "day out of range");
    if (p.usageCount < 0 || p.usageCount > 1000000)
        add(IssueCode::UsageOutOfRange, "usageCount", "usage out of range");
    if (p.builtin && !p.isTemplate)
        add(IssueCode::BuiltinNotTemplate, "builtin", "builtin implies template");
    // Mount/overlay policy consistency.
    const bool persistentWrite = hasAccess(p, PathAccess::Writable);
    if (p.mountMode == MountMode::ReadOnly) {
        if (persistentWrite)
            add(IssueCode::ReadOnlyPersistentWrite, "mountMode",
                "read-only root cannot have persistent writable paths");
        if (p.overlay == OverlayKind::PersistentUpper)
            add(IssueCode::ReadOnlyPersistentOverlay, "overlay",
                "read-only root cannot have a persistent overlay upper");
    }
    if (p.mountMode == MountMode::Overlay) {
        if (p.overlay == OverlayKind::None)
            add(IssueCode::OverlayMissing, "overlay", "overlay mode needs an upper layer");
        if (p.overlay == OverlayKind::TmpfsUpper && p.overlayQuotaMiB == 0)
            add(IssueCode::OverlayQuotaMissing, "overlayQuotaMiB",
                "tmpfs upper needs a quota");
    }
    if (p.mountMode == MountMode::ReadWrite && p.overlay != OverlayKind::None)
        add(IssueCode::ReadWriteOverlay, "overlay", "read-write root has no overlay");
    if (p.mountMode == MountMode::Ephemeral && persistentWrite)
        add(IssueCode::EphemeralPersistentWrite, "mountMode",
            "ephemeral root cannot have persistent writable paths");
    if (p.recovery == RecoveryMode::JournalReplay && p.journalSizeMiB == 0)
        add(IssueCode::JournalMissing, "journalSizeMiB",
            "journal replay needs a journal size");
    if (p.sync == SyncPolicy::Periodic && p.checkpointIntervalMin == 0)
        add(IssueCode::CheckpointMissing, "checkpointIntervalMin",
            "periodic sync needs a checkpoint interval");
    if (p.medium == Medium::RamDisk && p.enduranceTbw != 0.0)
        add(IssueCode::RamDiskEndurance, "enduranceTbw", "ram disk has no TBW rating");
    if (p.medium == Medium::RamDisk && p.wearLevelPercent != 0.0)
        add(IssueCode::RamDiskWear, "wearLevelPercent", "ram disk does not wear");
    return issues;
}
bool validProfile(const Profile& profile) { return validateProfile(profile).empty(); }

std::vector<std::pair<std::string, std::vector<Issue>>>
validateSet(const std::vector<Profile>& profiles) {
    std::vector<std::pair<std::string, std::vector<Issue>>> out;
    std::set<std::string> seen;
    for (const Profile& p : profiles) {
        std::vector<Issue> issues = validateProfile(p);
        if (!seen.insert(p.id).second)
            issues.push_back({IssueCode::DuplicateId, "id", "duplicate profile id"});
        if (!issues.empty()) out.push_back({p.id, std::move(issues)});
    }
    return out;
}

std::vector<Issue> validateJournalEntry(const JournalEntry& e) {
    std::vector<Issue> issues;
    if (e.sequence < 1)
        issues.push_back({IssueCode::CounterOutOfRange, "sequence", "sequence >= 1"});
    if (e.day < 0 || e.day > 100000)
        issues.push_back({IssueCode::DayOutOfRange, "day", "day out of range"});
    if (!slugOk(e.profileId, 64, true))
        issues.push_back({IssueCode::BadId, "profileId", "profile id must be a slug"});
    if (e.detail.size() > 160 || !noControl(e.detail))
        issues.push_back({IssueCode::BadDescription, "detail", "detail <=160 chars"});
    return issues;
}

std::vector<PathRule> writablePaths(const Profile& profile) {
    std::vector<PathRule> out;
    for (const PathRule& rule : profile.paths)
        if (rule.access == PathAccess::Writable || rule.access == PathAccess::Ephemeral)
            out.push_back(rule);
    return out;
}
bool readOnlyRoot(const Profile& profile) {
    return profile.mountMode == MountMode::ReadOnly ||
           profile.mountMode == MountMode::Overlay;
}

WearBudget wearBudget(const Profile& p, int targetYears) {
    WearBudget budget;
    if (targetYears < 1) targetYears = 1;
    if (targetYears > 50) targetYears = 50;
    if (p.medium == Medium::RamDisk) {
        budget.status = WearStatus::Ok;
        budget.projectedDays = 36500.0;
        budget.projectedYears = 100.0;
        budget.withinBudget = true;
        return budget;
    }
    if (p.enduranceTbw <= 0.0) return budget; // Unknown
    const double totalMiB = p.enduranceTbw * kMiBPerTbw;
    budget.remainingMiB = totalMiB * (1.0 - p.wearLevelPercent / 100.0);
    budget.dailyBudgetMiB = static_cast<int>(
        std::floor(budget.remainingMiB / (targetYears * 365.0)));
    if (p.wearLevelPercent >= 100.0) {
        budget.status = WearStatus::Exhausted;
        budget.projectedDays = 0.0;
        budget.projectedYears = 0.0;
        return budget;
    }
    if (p.dailyWriteMiB <= 0) {
        budget.projectedDays = 36500.0;
        budget.projectedYears = 100.0;
        budget.status = p.wearLevelPercent >= 90.0 ? WearStatus::Critical
                        : p.wearLevelPercent >= 70.0 ? WearStatus::Warn
                                                     : WearStatus::Ok;
        budget.withinBudget = true;
        return budget;
    }
    budget.projectedDays = budget.remainingMiB / p.dailyWriteMiB;
    budget.projectedYears = budget.projectedDays / 365.0;
    budget.headroomRatio =
        static_cast<double>(budget.dailyBudgetMiB) / p.dailyWriteMiB;
    budget.withinBudget = p.dailyWriteMiB <= budget.dailyBudgetMiB;
    if (budget.projectedYears < 1.0 || p.wearLevelPercent >= 90.0)
        budget.status = WearStatus::Critical;
    else if (budget.projectedYears < targetYears || p.wearLevelPercent >= 70.0)
        budget.status = WearStatus::Warn;
    else
        budget.status = WearStatus::Ok;
    return budget;
}
double projectedLifetimeDays(const Profile& profile) {
    return wearBudget(profile).projectedDays;
}

double dataLossRisk(const Profile& p) {
    double risk = 0.05;
    switch (p.mountMode) {
        case MountMode::ReadOnly: risk += 0.00; break;
        case MountMode::Ephemeral: risk += 0.05; break;
        case MountMode::Overlay:
            risk += p.overlay == OverlayKind::PersistentUpper ? 0.10 : 0.02;
            break;
        case MountMode::ReadWrite: risk += 0.30; break;
    }
    switch (p.sync) {
        case SyncPolicy::Never: risk += 0.35; break;
        case SyncPolicy::Periodic:
            risk += p.checkpointIntervalMin > 60 ? 0.20 : 0.10;
            break;
        case SyncPolicy::OnCommit: risk += 0.05; break;
        case SyncPolicy::FsyncEach: risk += 0.00; break;
    }
    switch (p.recovery) {
        case RecoveryMode::JournalReplay:
            risk += p.journalSizeMiB == 0 ? 0.25 : 0.00;
            break;
        case RecoveryMode::FsckCheck: risk += 0.10; break;
        case RecoveryMode::SnapshotRollback: risk += 0.05; break;
        case RecoveryMode::Manual: risk += 0.20; break;
    }
    if (p.maxBootChecks == 0) risk += 0.10;
    if (p.wearLevelPercent >= 90.0) risk += 0.10;
    if (p.recoveryState == RecoveryState::Failed) risk += 0.15;
    return quantize(std::clamp(risk, 0.0, 1.0), 0.001);
}

std::vector<Profile> builtinTemplates() {
    std::vector<Profile> out;
    auto base = [](const char* id, const char* name, Medium medium, MountMode mode,
                   OverlayKind overlay) {
        Profile p;
        p.id = id;
        p.name = name;
        p.medium = medium;
        p.mountMode = mode;
        p.overlay = overlay;
        p.isTemplate = true;
        p.builtin = true;
        p.maxBootChecks = 9;
        p.paths = {{"/", PathAccess::ReadOnly, 0},
                   {"/var/lib/lumen", PathAccess::Ephemeral, 256},
                   {"/tmp", PathAccess::Ephemeral, 512}};
        return p;
    };
    {
        Profile p = base("tpl-pi5-sd-overlay", "Pi5 SD overlay (show)", Medium::SdCard,
                         MountMode::Overlay, OverlayKind::TmpfsUpper);
        p.description = "Read-only root, tmpfs upper, journal replay on SD";
        p.tags = {"pi5", "sd", "show", "overlay"};
        p.capacityGiB = 64; p.enduranceTbw = 60.0; p.dailyWriteMiB = 128;
        p.overlayQuotaMiB = 1024; p.journalSizeMiB = 64;
        p.sync = SyncPolicy::OnCommit; p.favorite = true;
        out.push_back(p);
    }
    {
        Profile p = base("tpl-pi5-emmc-overlay", "Pi5 eMMC overlay", Medium::Emmc,
                         MountMode::Overlay, OverlayKind::PersistentUpper);
        p.description = "Read-only root, persistent upper for show data";
        p.tags = {"pi5", "emmc", "overlay"};
        p.paths[1] = {"/var/lib/lumen", PathAccess::Writable, 4096};
        p.capacityGiB = 32; p.enduranceTbw = 80.0; p.dailyWriteMiB = 256;
        p.overlayQuotaMiB = 4096; p.journalSizeMiB = 128;
        p.sync = SyncPolicy::Periodic; p.checkpointIntervalMin = 15;
        out.push_back(p);
    }
    {
        Profile p = base("tpl-pi5-sd-readonly", "Pi5 SD strict read-only",
                         Medium::SdCard, MountMode::ReadOnly, OverlayKind::None);
        p.description = "No persistent writes at all; ephemeral tmp only";
        p.tags = {"pi5", "sd", "read-only", "kiosk"};
        p.capacityGiB = 32; p.enduranceTbw = 40.0; p.dailyWriteMiB = 16;
        p.overlayQuotaMiB = 0; p.journalSizeMiB = 32;
        p.sync = SyncPolicy::FsyncEach;
        out.push_back(p);
    }
    {
        Profile p = base("tpl-nvme-readwrite", "NVMe read-write (dev)", Medium::Nvme,
                         MountMode::ReadWrite, OverlayKind::None);
        p.description = "Development profile, full read-write root";
        p.tags = {"nvme", "dev"};
        p.paths = {{"/", PathAccess::Writable, 0},
                   {"/var/lib/lumen", PathAccess::Writable, 8192}};
        p.capacityGiB = 512; p.enduranceTbw = 600.0; p.dailyWriteMiB = 4096;
        p.overlayQuotaMiB = 0; p.journalSizeMiB = 256;
        p.recovery = RecoveryMode::FsckCheck;
        out.push_back(p);
    }
    {
        Profile p = base("tpl-usb-ssd-snapshot", "USB SSD snapshot rollback",
                         Medium::UsbSsd, MountMode::Overlay,
                         OverlayKind::PersistentUpper);
        p.description = "Persistent upper with snapshot rollback recovery";
        p.tags = {"usb-ssd", "snapshot"};
        p.paths[1] = {"/var/lib/lumen", PathAccess::Writable, 8192};
        p.capacityGiB = 256; p.enduranceTbw = 300.0; p.dailyWriteMiB = 1024;
        p.overlayQuotaMiB = 16384; p.journalSizeMiB = 0;
        p.recovery = RecoveryMode::SnapshotRollback;
        out.push_back(p);
    }
    {
        Profile p = base("tpl-ramdisk-ephemeral", "RAM disk ephemeral",
                         Medium::RamDisk, MountMode::Ephemeral,
                         OverlayKind::TmpfsUpper);
        p.description = "Everything ephemeral, zero wear, state lost on reboot";
        p.tags = {"ram", "ephemeral", "kiosk"};
        p.capacityGiB = 8; p.enduranceTbw = 0.0; p.dailyWriteMiB = 2048;
        p.overlayQuotaMiB = 2048; p.journalSizeMiB = 16;
        out.push_back(p);
    }
    return out;
}

// --- Registry ---------------------------------------------------------------

void Registry::pushSnapshot(Snapshot snapshot) {
    undo_.push_back(std::move(snapshot));
    if (undo_.size() > kHistoryCap) undo_.erase(undo_.begin());
    redo_.clear();
}
void Registry::pushHistory() { pushSnapshot({profiles_, journal_}); }

std::optional<std::size_t> Registry::indexOf(std::string_view id) const {
    for (std::size_t i = 0; i < profiles_.size(); ++i)
        if (profiles_[i].id == id) return i;
    return std::nullopt;
}
const Profile* Registry::find(std::string_view id) const {
    auto idx = indexOf(id);
    return idx ? &profiles_[*idx] : nullptr;
}
Profile* Registry::findMut(std::string_view id) {
    auto idx = indexOf(id);
    return idx ? &profiles_[*idx] : nullptr;
}
std::vector<std::string> Registry::ids() const {
    std::vector<std::string> out;
    for (const Profile& p : profiles_) out.push_back(p.id);
    return out;
}

bool Registry::add(Profile profile) {
    normalize(profile);
    if (!validProfile(profile) || find(profile.id)) return false;
    pushHistory();
    profiles_.push_back(std::move(profile));
    return true;
}
bool Registry::remove(std::string_view id) {
    auto idx = indexOf(id);
    if (!idx || profiles_[*idx].locked) return false;
    pushHistory();
    profiles_.erase(profiles_.begin() + static_cast<std::ptrdiff_t>(*idx));
    return true;
}
bool Registry::commitEdit(std::size_t index, Profile copy) {
    if (profiles_[index].locked) return false;
    normalize(copy);
    if (!validProfile(copy)) return false;
    if (copy == profiles_[index]) return true; // no-op: no history entry
    pushHistory();
    profiles_[index] = std::move(copy);
    return true;
}
bool Registry::rename(std::string_view id, std::string name) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Profile copy = profiles_[*idx];
    copy.name = std::move(name);
    return commitEdit(*idx, std::move(copy));
}
bool Registry::duplicate(std::string_view id, std::string newId) {
    const Profile* src = find(id);
    if (!src || find(newId)) return false;
    Profile copy = *src;
    copy.id = std::move(newId);
    copy.builtin = false;
    copy.locked = false;
    copy.usageCount = 0;
    if (!validProfile(copy)) return false;
    pushHistory();
    profiles_.push_back(std::move(copy));
    return true;
}

#define ROFS_SETTER(name, type, field)                                            \
    bool Registry::name(std::string_view id, type value) {                        \
        auto idx = indexOf(id);                                                   \
        if (!idx) return false;                                                   \
        Profile copy = profiles_[*idx];                                           \
        copy.field = std::move(value);                                            \
        return commitEdit(*idx, std::move(copy));                                 \
    }
ROFS_SETTER(setFavorite, bool, favorite)
ROFS_SETTER(setTemplate, bool, isTemplate)
ROFS_SETTER(setDescription, std::string, description)
ROFS_SETTER(setMedium, Medium, medium)
ROFS_SETTER(setSyncPolicy, SyncPolicy, sync)
ROFS_SETTER(setRecoveryMode, RecoveryMode, recovery)
ROFS_SETTER(setTags, std::vector<std::string>, tags)
ROFS_SETTER(setPaths, std::vector<PathRule>, paths)
ROFS_SETTER(setCapacityGiB, int, capacityGiB)
ROFS_SETTER(setEnduranceTbw, double, enduranceTbw)
ROFS_SETTER(setDailyWriteMiB, int, dailyWriteMiB)
ROFS_SETTER(setWearLevelPercent, double, wearLevelPercent)
ROFS_SETTER(setReservedPercent, int, reservedPercent)
ROFS_SETTER(setOverlayQuotaMiB, int, overlayQuotaMiB)
ROFS_SETTER(setJournalSizeMiB, int, journalSizeMiB)
ROFS_SETTER(setCheckpointIntervalMin, int, checkpointIntervalMin)
ROFS_SETTER(setMaxBootChecks, int, maxBootChecks)
#undef ROFS_SETTER

bool Registry::setLocked(std::string_view id, bool value) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Profile copy = profiles_[*idx];
    copy.locked = value;
    if (!value) { // unlocking always allowed, bypasses the locked guard
        normalize(copy);
        if (!validProfile(copy)) return false;
        if (copy == profiles_[*idx]) return true;
        pushHistory();
        profiles_[*idx] = std::move(copy);
        return true;
    }
    return commitEdit(*idx, std::move(copy));
}
bool Registry::setMountMode(std::string_view id, MountMode mode, OverlayKind overlay) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Profile copy = profiles_[*idx];
    copy.mountMode = mode;
    copy.overlay = overlay;
    return commitEdit(*idx, std::move(copy));
}
bool Registry::addTag(std::string_view id, std::string tag) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Profile copy = profiles_[*idx];
    copy.tags.push_back(std::move(tag));
    return commitEdit(*idx, std::move(copy));
}
bool Registry::removeTag(std::string_view id, std::string_view tag) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Profile copy = profiles_[*idx];
    auto it = std::find(copy.tags.begin(), copy.tags.end(), tag);
    if (it == copy.tags.end()) return false;
    copy.tags.erase(it);
    return commitEdit(*idx, std::move(copy));
}
bool Registry::addPathRule(std::string_view id, PathRule rule) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Profile copy = profiles_[*idx];
    copy.paths.push_back(std::move(rule));
    return commitEdit(*idx, std::move(copy));
}
bool Registry::removePathRule(std::string_view id, std::string_view path) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Profile copy = profiles_[*idx];
    auto it = std::find_if(copy.paths.begin(), copy.paths.end(),
                           [&](const PathRule& r) { return r.path == path; });
    if (it == copy.paths.end()) return false;
    copy.paths.erase(it);
    return commitEdit(*idx, std::move(copy));
}
bool Registry::recordUse(std::string_view id, int day) {
    auto idx = indexOf(id);
    if (!idx) return false;
    Profile copy = profiles_[*idx];
    copy.usageCount += 1;
    copy.updatedDay = day;
    return commitEdit(*idx, std::move(copy));
}
bool Registry::move(std::string_view id, std::size_t newIndex) {
    auto idx = indexOf(id);
    if (!idx || newIndex >= profiles_.size()) return false;
    if (*idx == newIndex) return true;
    pushHistory();
    Profile item = profiles_[*idx];
    profiles_.erase(profiles_.begin() + static_cast<std::ptrdiff_t>(*idx));
    profiles_.insert(profiles_.begin() + static_cast<std::ptrdiff_t>(newIndex),
                     std::move(item));
    return true;
}

int Registry::loadTemplates() {
    int added = 0;
    std::vector<Profile> fresh;
    for (Profile& p : builtinTemplates())
        if (!find(p.id)) fresh.push_back(std::move(p));
    if (fresh.empty()) return 0;
    pushHistory();
    for (Profile& p : fresh) {
        profiles_.push_back(std::move(p));
        ++added;
    }
    return added;
}
bool Registry::instantiateTemplate(std::string_view templateId, std::string newId,
                                   std::string name, int day) {
    const Profile* src = find(templateId);
    if (!src || !src->isTemplate || find(newId)) return false;
    Profile copy = *src;
    copy.id = std::move(newId);
    copy.name = std::move(name);
    copy.isTemplate = false;
    copy.builtin = false;
    copy.locked = false;
    copy.favorite = false;
    copy.powerLossCount = 0;
    copy.bootCount = 0;
    copy.recoveryState = RecoveryState::Unknown;
    copy.usageCount = 0;
    copy.updatedDay = day;
    normalize(copy);
    if (!validProfile(copy)) return false;
    pushHistory();
    profiles_.push_back(std::move(copy));
    return true;
}

std::vector<std::string> Registry::search(const Filter& filter) const {
    std::vector<const Profile*> matched;
    for (const Profile& p : profiles_) {
        if (!filter.query.empty()) {
            bool hit = containsCi(p.id, filter.query) ||
                       containsCi(p.name, filter.query) ||
                       containsCi(p.description, filter.query) ||
                       containsCi(mediumName(p.medium), filter.query) ||
                       containsCi(mountModeName(p.mountMode), filter.query) ||
                       containsCi(overlayKindName(p.overlay), filter.query) ||
                       containsCi(syncPolicyName(p.sync), filter.query) ||
                       containsCi(recoveryModeName(p.recovery), filter.query) ||
                       containsCi(recoveryStateName(p.recoveryState), filter.query);
            for (const std::string& tag : p.tags) hit = hit || containsCi(tag, filter.query);
            for (const PathRule& rule : p.paths)
                hit = hit || containsCi(rule.path, filter.query) ||
                      containsCi(pathAccessName(rule.access), filter.query);
            if (!hit) continue;
        }
        if (!filter.tag.empty()) {
            bool hit = false;
            for (const std::string& tag : p.tags)
                hit = hit || lower(tag) == lower(filter.tag);
            if (!hit) continue;
        }
        if (filter.medium && p.medium != *filter.medium) continue;
        if (filter.mountMode && p.mountMode != *filter.mountMode) continue;
        if (filter.recoveryState && p.recoveryState != *filter.recoveryState) continue;
        if (filter.favoritesOnly && !p.favorite) continue;
        if (filter.templatesOnly && !p.isTemplate) continue;
        if (filter.builtinOnly && !p.builtin) continue;
        if (filter.readOnlyRootOnly && !readOnlyRoot(p)) continue;
        if (p.wearLevelPercent > filter.maxWearPercent) continue;
        if (p.capacityGiB < filter.minCapacityGiB) continue;
        matched.push_back(&p);
    }
    if (filter.sort != SortKey::Registry) {
        std::stable_sort(matched.begin(), matched.end(),
                         [&](const Profile* a, const Profile* b) {
            int cmp = 0;
            auto cmpStr = [](const std::string& x, const std::string& y) {
                return x < y ? -1 : (x > y ? 1 : 0);
            };
            auto cmpNum = [](double x, double y) { return x < y ? -1 : (x > y ? 1 : 0); };
            switch (filter.sort) {
                case SortKey::Name: cmp = cmpStr(lower(a->name), lower(b->name)); break;
                case SortKey::Medium:
                    cmp = cmpStr(mediumName(a->medium), mediumName(b->medium)); break;
                case SortKey::MountMode:
                    cmp = cmpStr(mountModeName(a->mountMode),
                                 mountModeName(b->mountMode)); break;
                case SortKey::Wear:
                    cmp = cmpNum(a->wearLevelPercent, b->wearLevelPercent); break;
                case SortKey::DailyWrite:
                    cmp = cmpNum(a->dailyWriteMiB, b->dailyWriteMiB); break;
                case SortKey::Lifetime: {
                    const double la = projectedLifetimeDays(*a);
                    const double lb = projectedLifetimeDays(*b);
                    // Unknown lifetime (-1) always sorts last, either direction.
                    if ((la < 0) != (lb < 0)) return lb < 0;
                    cmp = cmpNum(la, lb);
                    break;
                }
                case SortKey::Updated: cmp = cmpNum(a->updatedDay, b->updatedDay); break;
                case SortKey::Usage: cmp = cmpNum(a->usageCount, b->usageCount); break;
                case SortKey::Registry: break;
            }
            if (cmp == 0) cmp = cmpStr(a->id, b->id);
            return filter.ascending ? cmp < 0 : cmp > 0;
        });
    } else if (!filter.ascending) {
        std::reverse(matched.begin(), matched.end());
    }
    std::vector<std::string> out;
    for (const Profile* p : matched) out.push_back(p->id);
    return out;
}

namespace {
std::vector<std::pair<std::string, int>> countSorted(const std::map<std::string, int>& m) {
    return {m.begin(), m.end()}; // std::map is already name-sorted
}
} // namespace

std::vector<std::pair<std::string, int>> Registry::media() const {
    std::map<std::string, int> counts;
    for (const Profile& p : profiles_) counts[mediumName(p.medium)] += 1;
    return countSorted(counts);
}
std::vector<std::pair<std::string, int>> Registry::mountModes() const {
    std::map<std::string, int> counts;
    for (const Profile& p : profiles_) counts[mountModeName(p.mountMode)] += 1;
    return countSorted(counts);
}
std::vector<std::pair<std::string, int>> Registry::tags() const {
    std::map<std::string, int> counts;
    for (const Profile& p : profiles_)
        for (const std::string& tag : p.tags) counts[tag] += 1;
    return countSorted(counts);
}

Stats Registry::stats() const {
    Stats s;
    s.total = profiles_.size();
    s.journalEntries = journal_.size();
    double wearSum = 0.0;
    double writeSum = 0.0;
    double bestWear = -1.0;
    double bestLife = -1.0;
    for (const Profile& p : profiles_) {
        if (p.isTemplate) s.templates += 1;
        if (p.favorite) s.favorites += 1;
        if (readOnlyRoot(p)) s.readOnlyRoot += 1;
        if (p.medium == Medium::SdCard || p.medium == Medium::Emmc) s.sdOrEmmc += 1;
        if (p.recoveryState == RecoveryState::Recovered) s.recovered += 1;
        if (p.recoveryState == RecoveryState::Failed) s.failed += 1;
        s.totalPowerLosses += p.powerLossCount;
        wearSum += p.wearLevelPercent;
        writeSum += p.dailyWriteMiB;
        if (p.wearLevelPercent > bestWear ||
            (p.wearLevelPercent == bestWear && p.id < s.mostWornId)) {
            bestWear = p.wearLevelPercent;
            s.mostWornId = p.id;
        }
        const double life = projectedLifetimeDays(p);
        if (life >= 0 && (life > bestLife ||
                          (life == bestLife && p.id < s.longestLifeId))) {
            bestLife = life;
            s.longestLifeId = p.id;
        }
    }
    if (s.total > 0) {
        s.averageWearPercent = wearSum / static_cast<double>(s.total);
        s.averageDailyWriteMiB = writeSum / static_cast<double>(s.total);
    }
    return s;
}

std::vector<std::pair<std::string, std::vector<Issue>>> Registry::validateAll() const {
    return validateSet(profiles_);
}

WearBudget Registry::wearBudgetFor(std::string_view id, int targetYears) const {
    const Profile* p = find(id);
    if (!p) return WearBudget{};
    return wearBudget(*p, targetYears);
}
std::vector<std::string> Registry::wearAlerts(double days) const {
    std::vector<std::pair<double, std::string>> hits;
    for (const Profile& p : profiles_) {
        const double life = projectedLifetimeDays(p);
        if (life >= 0 && life < days) hits.push_back({life, p.id});
    }
    std::sort(hits.begin(), hits.end());
    std::vector<std::string> out;
    for (auto& hit : hits) out.push_back(hit.second);
    return out;
}

// --- Recovery journal / checks model ----------------------------------------

namespace {
RecoveryReport buildReport(const Profile& p) {
    RecoveryReport report;
    report.valid = true;
    report.profileId = p.id;
    report.dataLossRisk = dataLossRisk(p);
    auto check = [&](const char* name, bool passed, std::string detail) {
        report.checks.push_back({name, passed, std::move(detail)});
    };
    check("root-read-only", readOnlyRoot(p) || p.mountMode == MountMode::Ephemeral,
          mountModeName(p.mountMode));
    check("no-persistent-write-on-readonly",
          !(p.mountMode == MountMode::ReadOnly && hasAccess(p, PathAccess::Writable)),
          std::to_string(writablePaths(p).size()) + " writable/ephemeral paths");
    check("journal-present",
          p.recovery != RecoveryMode::JournalReplay || p.journalSizeMiB > 0,
          std::to_string(p.journalSizeMiB) + " MiB journal");
    check("sync-policy", p.sync != SyncPolicy::Never, syncPolicyName(p.sync));
    check("checkpoint-interval",
          p.sync != SyncPolicy::Periodic || p.checkpointIntervalMin > 0,
          std::to_string(p.checkpointIntervalMin) + " min");
    check("boot-checks-enabled", p.maxBootChecks > 0,
          std::to_string(p.maxBootChecks) + " checks");
    const WearBudget budget = wearBudget(p);
    check("wear-headroom",
          budget.status == WearStatus::Ok || budget.status == WearStatus::Warn ||
              budget.status == WearStatus::Unknown,
          wearStatusName(budget.status));
    check("overlay-quota",
          p.overlay != OverlayKind::TmpfsUpper || p.overlayQuotaMiB > 0,
          std::to_string(p.overlayQuotaMiB) + " MiB overlay quota");
    check("previous-recovery", p.recoveryState != RecoveryState::Failed,
          recoveryStateName(p.recoveryState));
    if (static_cast<int>(report.checks.size()) > p.maxBootChecks && p.maxBootChecks > 0)
        report.checks.resize(static_cast<std::size_t>(p.maxBootChecks));
    const bool allPassed = std::all_of(report.checks.begin(), report.checks.end(),
                                       [](const RecoveryCheck& c) { return c.passed; });
    report.recovered = allPassed && report.dataLossRisk < 0.5;
    report.state = report.recovered ? RecoveryState::Recovered : RecoveryState::Failed;
    if (!readOnlyRoot(p)) report.actions.push_back("switch root to overlay/read-only");
    if (p.sync == SyncPolicy::Never) report.actions.push_back("enable on-commit sync");
    if (p.recovery == RecoveryMode::JournalReplay && p.journalSizeMiB == 0)
        report.actions.push_back("allocate a recovery journal");
    if (budget.status == WearStatus::Critical || budget.status == WearStatus::Exhausted)
        report.actions.push_back("replace medium or cut daily writes");
    if (report.actions.empty()) report.actions.push_back("no action needed (model)");
    return report;
}
} // namespace

RecoveryReport Registry::runRecoveryChecks(std::string_view id) const {
    const Profile* p = find(id);
    if (!p) return RecoveryReport{};
    return buildReport(*p);
}

void Registry::appendJournal(int day, JournalKind kind, std::string_view profileId,
                             bool ok, std::string detail) {
    JournalEntry entry;
    entry.sequence = journal_.empty() ? 1 : journal_.back().sequence + 1;
    entry.day = day;
    entry.kind = kind;
    entry.profileId = std::string(profileId);
    entry.ok = ok;
    entry.detail = std::move(detail);
    journal_.push_back(std::move(entry));
}

RecoveryReport Registry::simulatePowerLoss(std::string_view id, int day) {
    auto idx = indexOf(id);
    if (!idx || profiles_[*idx].locked || day < 0 || day > 100000)
        return RecoveryReport{};
    Profile copy = profiles_[*idx];
    copy.powerLossCount += 1;
    copy.bootCount += 1;
    copy.updatedDay = day;
    RecoveryReport report = buildReport(copy);
    copy.recoveryState = report.state;
    normalize(copy);
    if (!validProfile(copy)) return RecoveryReport{};
    pushHistory();
    profiles_[*idx] = copy;
    appendJournal(day, JournalKind::PowerLoss, id, false,
                  "simulated power loss (model)");
    appendJournal(day, JournalKind::RecoveryCheck, id, report.recovered,
                  report.recovered ? "recovery checks passed (model)"
                                   : "recovery checks failed (model)");
    if (report.recovered &&
        copy.recovery == RecoveryMode::SnapshotRollback)
        appendJournal(day, JournalKind::Rollback, id, true,
                      "snapshot rollback modelled");
    return report;
}
bool Registry::recordBoot(std::string_view id, int day) {
    auto idx = indexOf(id);
    if (!idx || profiles_[*idx].locked || day < 0 || day > 100000) return false;
    Profile copy = profiles_[*idx];
    copy.bootCount += 1;
    copy.updatedDay = day;
    if (copy.recoveryState == RecoveryState::Unknown)
        copy.recoveryState = RecoveryState::Clean;
    normalize(copy);
    if (!validProfile(copy)) return false;
    pushHistory();
    profiles_[*idx] = std::move(copy);
    appendJournal(day, JournalKind::Boot, id, true, "boot (model)");
    return true;
}
bool Registry::recordCheckpoint(std::string_view id, int day) {
    auto idx = indexOf(id);
    if (!idx || profiles_[*idx].locked || day < 0 || day > 100000) return false;
    pushHistory();
    appendJournal(day, JournalKind::Checkpoint, id, true, "checkpoint (model)");
    return true;
}
bool Registry::recordCleanShutdown(std::string_view id, int day) {
    auto idx = indexOf(id);
    if (!idx || profiles_[*idx].locked || day < 0 || day > 100000) return false;
    Profile copy = profiles_[*idx];
    copy.recoveryState = RecoveryState::Clean;
    copy.updatedDay = day;
    normalize(copy);
    if (!validProfile(copy)) return false;
    pushHistory();
    profiles_[*idx] = std::move(copy);
    appendJournal(day, JournalKind::CleanShutdown, id, true,
                  "clean shutdown (model)");
    return true;
}
std::vector<JournalEntry> Registry::journalFor(std::string_view profileId) const {
    std::vector<JournalEntry> out;
    for (const JournalEntry& e : journal_)
        if (e.profileId == profileId) out.push_back(e);
    return out;
}
std::vector<JournalEntry> Registry::journalOfKind(JournalKind kind) const {
    std::vector<JournalEntry> out;
    for (const JournalEntry& e : journal_)
        if (e.kind == kind) out.push_back(e);
    return out;
}
int Registry::pruneJournal(std::size_t maxEntries) {
    if (journal_.size() <= maxEntries) return 0;
    const int removed = static_cast<int>(journal_.size() - maxEntries);
    pushHistory();
    journal_.erase(journal_.begin(),
                   journal_.begin() + static_cast<std::ptrdiff_t>(removed));
    return removed;
}

// --- Batch -------------------------------------------------------------------

BatchResult Registry::batchSetFavorite(const std::vector<std::string>& ids, bool value) {
    BatchResult result;
    Snapshot before{profiles_, journal_};
    bool anyChange = false;
    for (const std::string& id : ids) {
        Profile* p = findMut(id);
        if (!p) { result.missing += 1; continue; }
        if (p->locked) { result.skippedLocked += 1; continue; }
        if (p->favorite != value) { p->favorite = value; result.changed += 1; anyChange = true; }
    }
    if (anyChange) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchAddTag(const std::vector<std::string>& ids, std::string tag) {
    BatchResult result;
    if (!slugOk(tag, 32, false)) {
        result.missing = static_cast<int>(ids.size());
        return result;
    }
    Snapshot before{profiles_, journal_};
    bool anyChange = false;
    for (const std::string& id : ids) {
        Profile* p = findMut(id);
        if (!p) { result.missing += 1; continue; }
        if (p->locked) { result.skippedLocked += 1; continue; }
        if (std::find(p->tags.begin(), p->tags.end(), tag) != p->tags.end()) continue;
        if (p->tags.size() >= 16) continue;
        p->tags.push_back(tag);
        result.changed += 1;
        anyChange = true;
    }
    if (anyChange) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchRemoveTag(const std::vector<std::string>& ids,
                                     std::string_view tag) {
    BatchResult result;
    Snapshot before{profiles_, journal_};
    bool anyChange = false;
    for (const std::string& id : ids) {
        Profile* p = findMut(id);
        if (!p) { result.missing += 1; continue; }
        if (p->locked) { result.skippedLocked += 1; continue; }
        auto it = std::find(p->tags.begin(), p->tags.end(), tag);
        if (it == p->tags.end()) continue;
        p->tags.erase(it);
        result.changed += 1;
        anyChange = true;
    }
    if (anyChange) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchSetSyncPolicy(const std::vector<std::string>& ids,
                                         SyncPolicy policy) {
    BatchResult result;
    Snapshot before{profiles_, journal_};
    bool anyChange = false;
    for (const std::string& id : ids) {
        Profile* p = findMut(id);
        if (!p) { result.missing += 1; continue; }
        if (p->locked) { result.skippedLocked += 1; continue; }
        Profile copy = *p;
        copy.sync = policy;
        if (!validProfile(copy)) continue;
        if (copy.sync != p->sync) { *p = copy; result.changed += 1; anyChange = true; }
    }
    if (anyChange) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchSetDailyWriteMiB(const std::vector<std::string>& ids, int value) {
    BatchResult result;
    Snapshot before{profiles_, journal_};
    bool anyChange = false;
    for (const std::string& id : ids) {
        Profile* p = findMut(id);
        if (!p) { result.missing += 1; continue; }
        if (p->locked) { result.skippedLocked += 1; continue; }
        Profile copy = *p;
        copy.dailyWriteMiB = value;
        if (!validProfile(copy)) continue;
        if (copy.dailyWriteMiB != p->dailyWriteMiB) {
            *p = copy; result.changed += 1; anyChange = true;
        }
    }
    if (anyChange) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchPrefixName(const std::vector<std::string>& ids,
                                      std::string_view prefix) {
    BatchResult result;
    Snapshot before{profiles_, journal_};
    bool anyChange = false;
    for (const std::string& id : ids) {
        Profile* p = findMut(id);
        if (!p) { result.missing += 1; continue; }
        if (p->locked) { result.skippedLocked += 1; continue; }
        Profile copy = *p;
        copy.name = std::string(prefix) + copy.name;
        if (!validProfile(copy)) continue;
        if (copy.name != p->name) { *p = copy; result.changed += 1; anyChange = true; }
    }
    if (anyChange) pushSnapshot(std::move(before));
    return result;
}
BatchResult Registry::batchDelete(const std::vector<std::string>& ids) {
    BatchResult result;
    Snapshot before{profiles_, journal_};
    bool anyChange = false;
    for (const std::string& id : ids) {
        auto idx = indexOf(id);
        if (!idx) { result.missing += 1; continue; }
        if (profiles_[*idx].locked) { result.skippedLocked += 1; continue; }
        profiles_.erase(profiles_.begin() + static_cast<std::ptrdiff_t>(*idx));
        result.changed += 1;
        anyChange = true;
    }
    if (anyChange) pushSnapshot(std::move(before));
    return result;
}

std::string Registry::report(ReportFormat format, const Filter& filter) const {
    const std::vector<std::string> order = search(filter);
    std::string out;
    if (format == ReportFormat::Csv)
        out += "id,name,medium,mount,overlay,sync,recovery,state,capacity_gib,"
               "endurance_tbw,daily_write_mib,wear_percent,lifetime_days,"
               "data_loss_risk,paths,tags\n";
    else if (format == ReportFormat::Markdown)
        out += "| id | name | medium | mount | wear % | lifetime days | risk |\n"
               "|---|---|---|---|---|---|---|\n";
    else
        out += "rofs profiles: " + std::to_string(order.size()) + "\n";
    for (const std::string& id : order) {
        const Profile* p = find(id);
        if (!p) continue;
        const double life = projectedLifetimeDays(*p);
        const std::string lifeText = life < 0 ? "unknown" : fmt1(life);
        if (format == ReportFormat::Csv) {
            out += csvField(p->id) + "," + csvField(p->name) + "," +
                   mediumName(p->medium) + "," + mountModeName(p->mountMode) + "," +
                   overlayKindName(p->overlay) + "," + syncPolicyName(p->sync) + "," +
                   recoveryModeName(p->recovery) + "," +
                   recoveryStateName(p->recoveryState) + "," +
                   std::to_string(p->capacityGiB) + "," + fmt1(p->enduranceTbw) + "," +
                   std::to_string(p->dailyWriteMiB) + "," + fmt3(p->wearLevelPercent) +
                   "," + lifeText + "," + fmt3(dataLossRisk(*p)) + "," +
                   std::to_string(p->paths.size()) + "," +
                   csvField(joinList(p->tags) == "-" ? "" : joinList(p->tags)) + "\n";
        } else if (format == ReportFormat::Markdown) {
            out += "| " + mdField(p->id) + " | " + mdField(p->name) + " | " +
                   mediumName(p->medium) + " | " + mountModeName(p->mountMode) +
                   " | " + fmt3(p->wearLevelPercent) + " | " + lifeText + " | " +
                   fmt3(dataLossRisk(*p)) + " |\n";
        } else {
            out += "- " + p->id + " | " + p->name + " | " + mediumName(p->medium) +
                   " | " + mountModeName(p->mountMode) + "/" +
                   overlayKindName(p->overlay) + " | wear " +
                   fmt3(p->wearLevelPercent) + "% | lifetime " + lifeText +
                   " d | risk " + fmt3(dataLossRisk(*p)) + "\n";
        }
    }
    return out;
}

// --- Import/export + codec ---------------------------------------------------
// Profile line fields (| separated, %-escaped):
// id|name|description|medium|mount|overlay|sync|recovery|state|paths|tags|
// capacity|tbw|daily|wear|reserved|overlayQuota|journal|checkpoint|bootChecks|
// powerLoss|boot|favorite|locked|template|builtin|updatedDay|usage
// paths: comma list of path:access:quota (path %-escaped, ':' escaped too).
// Journal line: journal|seq|day|kind|profileId|ok|detail

std::string Registry::encodeSnapshot(const std::vector<Profile>& profiles,
                                     const std::vector<JournalEntry>& journal) {
    std::string body = "LUMEN-ROFS/1\n";
    body += "count=" + std::to_string(profiles.size()) + "\n";
    for (const Profile& p : profiles) {
        std::string paths;
        for (std::size_t i = 0; i < p.paths.size(); ++i) {
            if (i) paths += ',';
            paths += escapeField(p.paths[i].path) + ":" +
                     pathAccessName(p.paths[i].access) + ":" +
                     std::to_string(p.paths[i].quotaMiB);
        }
        body += escapeField(p.id) + "|" + escapeField(p.name) + "|" +
                escapeField(p.description) + "|" + mediumName(p.medium) + "|" +
                mountModeName(p.mountMode) + "|" + overlayKindName(p.overlay) + "|" +
                syncPolicyName(p.sync) + "|" + recoveryModeName(p.recovery) + "|" +
                recoveryStateName(p.recoveryState) + "|" + paths + "|" +
                joinList(p.tags) + "|" + std::to_string(p.capacityGiB) + "|" +
                fmt1(p.enduranceTbw) + "|" + std::to_string(p.dailyWriteMiB) + "|" +
                fmt3(p.wearLevelPercent) + "|" + std::to_string(p.reservedPercent) +
                "|" + std::to_string(p.overlayQuotaMiB) + "|" +
                std::to_string(p.journalSizeMiB) + "|" +
                std::to_string(p.checkpointIntervalMin) + "|" +
                std::to_string(p.maxBootChecks) + "|" +
                std::to_string(p.powerLossCount) + "|" + std::to_string(p.bootCount) +
                "|" + (p.favorite ? "1" : "0") + "|" + (p.locked ? "1" : "0") + "|" +
                (p.isTemplate ? "1" : "0") + "|" + (p.builtin ? "1" : "0") + "|" +
                std::to_string(p.updatedDay) + "|" + std::to_string(p.usageCount) +
                "\n";
    }
    body += "journal=" + std::to_string(journal.size()) + "\n";
    for (const JournalEntry& e : journal) {
        body += "journal|" + std::to_string(e.sequence) + "|" +
                std::to_string(e.day) + "|" + journalKindName(e.kind) + "|" +
                escapeField(e.profileId) + "|" + (e.ok ? "1" : "0") + "|" +
                escapeField(e.detail) + "\n";
    }
    return body + checksumLine(body);
}

std::optional<Registry::Snapshot> Registry::parseProfile(std::string_view text,
                                                         bool withJournal) {
    // Split off and verify the checksum line (all-or-nothing).
    if (text.empty() || text.back() != '\n') return std::nullopt;
    const std::size_t checksumPos = text.rfind("checksum=");
    if (checksumPos == std::string_view::npos) return std::nullopt;
    const std::string_view body = text.substr(0, checksumPos);
    if (std::string(text.substr(checksumPos)) != checksumLine(body))
        return std::nullopt;
    std::vector<std::string_view> lines;
    for (std::string_view line : split(body, '\n'))
        if (!line.empty()) lines.push_back(line);
    if (lines.size() < 3 || lines[0] != "LUMEN-ROFS/1") return std::nullopt;
    if (lines[1].substr(0, 6) != "count=") return std::nullopt;
    auto count = parseInt(lines[1].substr(6));
    if (!count || *count < 0 || *count > 100000) return std::nullopt;
    const std::size_t journalHeader = 2 + static_cast<std::size_t>(*count);
    if (lines.size() <= journalHeader) return std::nullopt;
    if (lines[journalHeader].substr(0, 8) != "journal=") return std::nullopt;
    auto journalCount = parseInt(lines[journalHeader].substr(8));
    if (!journalCount || *journalCount < 0 || *journalCount > 1000000)
        return std::nullopt;
    if (lines.size() != journalHeader + 1 + static_cast<std::size_t>(*journalCount))
        return std::nullopt;
    if (!withJournal && *journalCount != 0) return std::nullopt;

    Snapshot snapshot;
    for (long long i = 0; i < *count; ++i) {
        const std::vector<std::string_view> f = split(lines[2 + static_cast<std::size_t>(i)], '|');
        if (f.size() != 28) return std::nullopt;
        Profile p;
        auto text0 = unescapeField(f[0]);
        auto text1 = unescapeField(f[1]);
        auto text2 = unescapeField(f[2]);
        auto medium = parseMedium(f[3]);
        auto mount = parseMountMode(f[4]);
        auto overlay = parseOverlayKind(f[5]);
        auto sync = parseSyncPolicy(f[6]);
        auto recovery = parseRecoveryMode(f[7]);
        auto state = parseRecoveryState(f[8]);
        auto tags = parseList(f[10]);
        if (!text0 || !text1 || !text2 || !medium || !mount || !overlay || !sync ||
            !recovery || !state || !tags)
            return std::nullopt;
        p.id = *text0; p.name = *text1; p.description = *text2;
        p.medium = *medium; p.mountMode = *mount; p.overlay = *overlay;
        p.sync = *sync; p.recovery = *recovery; p.recoveryState = *state;
        p.tags = *tags;
        if (f[9].empty()) return std::nullopt;
        for (std::string_view item : split(f[9], ',')) {
            const std::vector<std::string_view> parts = split(item, ':');
            if (parts.size() != 3) return std::nullopt;
            auto path = unescapeField(parts[0]);
            auto access = parsePathAccess(parts[1]);
            auto quota = parseInt(parts[2]);
            if (!path || !access || !quota) return std::nullopt;
            p.paths.push_back({*path, *access, static_cast<int>(*quota)});
        }
        auto capacity = parseInt(f[11]);
        auto tbw = parseDouble(f[12]);
        auto daily = parseInt(f[13]);
        auto wear = parseDouble(f[14]);
        auto reserved = parseInt(f[15]);
        auto overlayQuota = parseInt(f[16]);
        auto journalSize = parseInt(f[17]);
        auto checkpoint = parseInt(f[18]);
        auto bootChecks = parseInt(f[19]);
        auto powerLoss = parseInt(f[20]);
        auto boot = parseInt(f[21]);
        auto updatedDay = parseInt(f[26]);
        auto usage = parseInt(f[27]);
        if (!capacity || !tbw || !daily || !wear || !reserved || !overlayQuota ||
            !journalSize || !checkpoint || !bootChecks || !powerLoss || !boot ||
            !updatedDay || !usage)
            return std::nullopt;
        auto flag = [](std::string_view s) -> std::optional<bool> {
            if (s == "0") return false;
            if (s == "1") return true;
            return std::nullopt;
        };
        auto favorite = flag(f[22]);
        auto locked = flag(f[23]);
        auto isTemplate = flag(f[24]);
        auto builtin = flag(f[25]);
        if (!favorite || !locked || !isTemplate || !builtin) return std::nullopt;
        p.capacityGiB = static_cast<int>(*capacity);
        p.enduranceTbw = *tbw;
        p.dailyWriteMiB = static_cast<int>(*daily);
        p.wearLevelPercent = *wear;
        p.reservedPercent = static_cast<int>(*reserved);
        p.overlayQuotaMiB = static_cast<int>(*overlayQuota);
        p.journalSizeMiB = static_cast<int>(*journalSize);
        p.checkpointIntervalMin = static_cast<int>(*checkpoint);
        p.maxBootChecks = static_cast<int>(*bootChecks);
        p.powerLossCount = static_cast<int>(*powerLoss);
        p.bootCount = static_cast<int>(*boot);
        p.favorite = *favorite; p.locked = *locked;
        p.isTemplate = *isTemplate; p.builtin = *builtin;
        p.updatedDay = static_cast<int>(*updatedDay);
        p.usageCount = static_cast<int>(*usage);
        normalize(p);
        snapshot.profiles.push_back(std::move(p));
    }
    if (!validateSet(snapshot.profiles).empty()) return std::nullopt;
    int lastSequence = 0;
    for (long long i = 0; i < *journalCount; ++i) {
        const std::vector<std::string_view> f =
            split(lines[journalHeader + 1 + static_cast<std::size_t>(i)], '|');
        if (f.size() != 7 || f[0] != "journal") return std::nullopt;
        auto sequence = parseInt(f[1]);
        auto day = parseInt(f[2]);
        auto kind = parseJournalKind(f[3]);
        auto profileId = unescapeField(f[4]);
        auto detail = unescapeField(f[6]);
        if (!sequence || !day || !kind || !profileId || !detail) return std::nullopt;
        if (f[5] != "0" && f[5] != "1") return std::nullopt;
        JournalEntry entry;
        entry.sequence = static_cast<int>(*sequence);
        entry.day = static_cast<int>(*day);
        entry.kind = *kind;
        entry.profileId = *profileId;
        entry.ok = f[5] == "1";
        entry.detail = *detail;
        if (!validateJournalEntry(entry).empty()) return std::nullopt;
        if (entry.sequence <= lastSequence) return std::nullopt;
        lastSequence = entry.sequence;
        snapshot.journal.push_back(std::move(entry));
    }
    return snapshot;
}

std::string Registry::exportText(const std::vector<std::string>& ids) const {
    std::vector<Profile> selected;
    if (ids.empty()) {
        selected = profiles_;
    } else {
        for (const std::string& id : ids)
            if (const Profile* p = find(id)) selected.push_back(*p);
    }
    return encodeSnapshot(selected, {});
}

ImportResult Registry::importText(std::string_view text, MergePolicy policy) {
    ImportResult result;
    auto parsed = parseProfile(text, false);
    if (!parsed) {
        result.invalid = 1;
        return result;
    }
    Snapshot before{profiles_, journal_};
    bool anyChange = false;
    for (Profile& incoming : parsed->profiles) {
        auto idx = indexOf(incoming.id);
        if (!idx) {
            profiles_.push_back(incoming);
            result.added += 1;
            anyChange = true;
            continue;
        }
        switch (policy) {
            case MergePolicy::SkipExisting:
                result.skipped += 1;
                break;
            case MergePolicy::ReplaceExisting:
                if (profiles_[*idx].locked) {
                    result.skipped += 1;
                } else {
                    profiles_[*idx] = incoming;
                    result.replaced += 1;
                    anyChange = true;
                }
                break;
            case MergePolicy::RenameIncoming: {
                std::string candidate = incoming.id + "-imported";
                int suffix = 2;
                while (find(candidate)) {
                    candidate = incoming.id + "-imported-" + std::to_string(suffix++);
                    if (candidate.size() > 64) { candidate.clear(); break; }
                }
                if (candidate.empty() || candidate.size() > 64) {
                    result.skipped += 1;
                    break;
                }
                incoming.id = candidate;
                incoming.builtin = false;
                if (!validProfile(incoming)) { result.skipped += 1; break; }
                profiles_.push_back(incoming);
                result.renamed += 1;
                result.added += 1;
                anyChange = true;
                break;
            }
        }
    }
    if (anyChange) pushSnapshot(std::move(before));
    return result;
}

std::string Registry::encode() const { return encodeSnapshot(profiles_, journal_); }

bool Registry::decode(std::string_view text) {
    auto parsed = parseProfile(text, true);
    if (!parsed) return false;
    profiles_ = std::move(parsed->profiles);
    journal_ = std::move(parsed->journal);
    undo_.clear();
    redo_.clear();
    teach_ = TeachStats{};
    return true;
}

// --- A11y / undo / AI ---------------------------------------------------------

std::vector<A11yNode> Registry::a11yNodes() const {
    std::vector<A11yNode> out;
    for (const Profile& p : profiles_) {
        out.push_back({p.id, p.name, "filesystem-profile",
                       mediumName(p.medium) + " " + mountModeName(p.mountMode) +
                           ", wear " + fmt3(p.wearLevelPercent) + "%, recovery " +
                           recoveryStateName(p.recoveryState),
                       true, p.favorite});
    }
    return out;
}
std::string Registry::announce(std::string_view id) const {
    const Profile* p = find(id);
    if (!p) return "Profile not found";
    const double life = projectedLifetimeDays(*p);
    return p->name + ", " + mediumName(p->medium) + ", " +
           mountModeName(p->mountMode) + " root, wear " +
           fmt3(p->wearLevelPercent) + " percent, projected lifetime " +
           (life < 0 ? std::string("unknown") : fmt1(life) + " days") +
           ", recovery " + recoveryStateName(p->recoveryState);
}

bool Registry::undo() {
    if (undo_.empty()) return false;
    redo_.push_back({profiles_, journal_});
    Snapshot snapshot = std::move(undo_.back());
    undo_.pop_back();
    profiles_ = std::move(snapshot.profiles);
    journal_ = std::move(snapshot.journal);
    return true;
}
bool Registry::redo() {
    if (redo_.empty()) return false;
    undo_.push_back({profiles_, journal_});
    Snapshot snapshot = std::move(redo_.back());
    redo_.pop_back();
    profiles_ = std::move(snapshot.profiles);
    journal_ = std::move(snapshot.journal);
    return true;
}

Intent Registry::proposeApply(std::string_view id) const {
    Intent intent;
    const Profile* p = find(id);
    if (!p) {
        intent.explanation = "profile not found";
        return intent;
    }
    intent.profileId = p->id;
    intent.valid = validProfile(*p) && p->recoveryState != RecoveryState::Failed;
    intent.confidence = quantize(1.0 - dataLossRisk(*p), 0.001);
    intent.explanation =
        "preview only: " + mediumName(p->medium) + " " + mountModeName(p->mountMode) +
        " root, data-loss risk " + fmt3(dataLossRisk(*p)) +
        "; nothing is mounted in demo mode";
    return intent;
}
Intent Registry::proposeForMedium(Medium medium) const {
    const Profile* best = nullptr;
    for (const Profile& p : profiles_) {
        if (p.medium != medium || p.isTemplate) continue;
        if (p.recoveryState == RecoveryState::Failed) continue;
        if (!best) { best = &p; continue; }
        const double risk = dataLossRisk(p);
        const double bestRisk = dataLossRisk(*best);
        if (risk < bestRisk ||
            (risk == bestRisk && readOnlyRoot(p) && !readOnlyRoot(*best)) ||
            (risk == bestRisk && readOnlyRoot(p) == readOnlyRoot(*best) &&
             p.wearLevelPercent < best->wearLevelPercent) ||
            (risk == bestRisk && readOnlyRoot(p) == readOnlyRoot(*best) &&
             p.wearLevelPercent == best->wearLevelPercent && p.id < best->id))
            best = &p;
    }
    if (!best) {
        Intent intent;
        intent.explanation = "no usable profile for medium " + mediumName(medium);
        return intent;
    }
    return proposeApply(best->id);
}
bool Registry::teach(std::string_view id, bool accepted, bool edited) {
    if (!find(id)) return false;
    if (edited) teach_.edited += 1;
    else if (accepted) teach_.accepted += 1;
    else teach_.rejected += 1;
    return true;
}

} // namespace lumen::rofs
