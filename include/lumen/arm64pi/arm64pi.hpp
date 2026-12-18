#pragma once
// M18.01 ARM64 build & packaging — data models only.
// Target profiles (Pi 5 Cortex-A76, generic aarch64), compiler-flag/NEON
// capability model, packaging manifests (deb/AppImage/tarball) and
// cross-compile plan checks are described as data. NO OS calls, no process
// spawning, no filesystem probing, no physical output. Demo only.
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::arm64pi {

enum class CpuKind { CortexA76, CortexA72, CortexA55, GenericAarch64 };
enum class PackageKind { Deb, AppImage, Tarball };
enum class OptLevel { Debug, O2, O3, Os };
enum class MergePolicy { SkipExisting, ReplaceExisting, FailOnDuplicate };
enum class SortKey { Name, Cores, Ram, Clock, PerfScore };
enum class Error {
    Ok, EmptyId, InvalidName, DuplicateId, UnknownProfile, UnknownManifest,
    UnknownPlan, UnknownTemplate, InvalidCores, InvalidRam, InvalidClock,
    InvalidTriple, InvalidMarch, MissingNeon, CapabilityConflict,
    InvalidVersion, EmptyManifest, DuplicateFile, InvalidFilePath,
    MissingEntryPoint, MissingDependency, InvalidFileSize, InvalidJobs,
    ParseError, ChecksumMismatch, NotFound
};

std::string toString(CpuKind k);
std::string toString(PackageKind k);
std::string toString(OptLevel o);
std::string toString(MergePolicy p);
std::string toString(Error e);
std::optional<CpuKind> cpuKindFromString(const std::string& s);
std::optional<PackageKind> packageKindFromString(const std::string& s);
std::optional<OptLevel> optLevelFromString(const std::string& s);
std::optional<MergePolicy> mergePolicyFromString(const std::string& s);

// NEON / ARMv8 extension capability model (flags only, nothing is probed).
struct Capabilities {
    bool neon = true;      // Advanced SIMD, baseline on aarch64
    bool fp16 = false;     // half-precision float
    bool dotProd = false;  // UDOT/SDOT (armv8.2 dotprod)
    bool crc32 = false;
    bool crypto = false;   // AES/SHA
    bool lse = false;      // large system extensions (atomics)
    bool rcpc = false;     // release-consistent processor consistent
    bool sve = false;      // scalable vector extension
    int featureCount() const;
    // Extension suffixes for -march=..., deterministic order.
    std::vector<std::string> marchExtensions() const;
    bool operator==(const Capabilities& o) const;
};

struct TargetProfile {
    std::string id;
    std::string name;
    CpuKind cpu = CpuKind::GenericAarch64;
    int cores = 4;
    int ramMb = 4096;
    int clockMhz = 1800;
    std::string triple = "aarch64-linux-gnu";
    std::string march = "armv8-a";   // base, extensions appended from caps
    std::string mtune;               // empty = same as cpu default
    Capabilities caps;
    OptLevel opt = OptLevel::O2;
    bool lto = false;
    bool pie = true;
    std::string notes;
    int perfScore() const;           // deterministic relative model score
    std::string effectiveMtune() const;
    std::string marchFlag() const;   // e.g. armv8.2-a+crc+fp16+dotprod
    // Full deterministic compiler flag list for an opt level.
    std::vector<std::string> compilerFlags(OptLevel level) const;
    std::vector<std::string> compilerFlags() const { return compilerFlags(opt); }
    std::string flagString(OptLevel level) const;
    bool operator==(const TargetProfile& o) const;
};
Error validateProfile(const TargetProfile& p);

struct PackageFile {
    std::string path;
    int sizeKb = 0;
    bool executable = false;
    bool operator==(const PackageFile& o) const {
        return path == o.path && sizeKb == o.sizeKb && executable == o.executable;
    }
};

struct PackageManifest {
    std::string id;
    std::string name;                 // package name, e.g. "lumen"
    PackageKind kind = PackageKind::Deb;
    std::string targetId;             // profile this package is built for
    std::string version = "1.0.0";    // x.y.z
    std::string architecture = "arm64";
    std::string maintainer;
    std::string description;
    std::vector<PackageFile> files;
    std::vector<std::string> dependencies;  // e.g. "libqt6core6 (>= 6.5)"
    int totalSizeKb() const;
    int executableCount() const;
    bool hasFile(const std::string& path) const;
    bool operator==(const PackageManifest& o) const;
};
Error validateManifest(const PackageManifest& m);
bool isValidVersion(const std::string& v);

struct CrossPlan {
    std::string id;
    std::string name;
    std::string targetId;
    std::string hostTriple = "x86_64-linux-gnu";
    std::string compiler = "aarch64-linux-gnu-g++";  // model string only
    std::string sysroot;                              // model path only
    int parallelJobs = 4;
    bool ccache = true;
    bool runTestsOnTarget = false;  // cross builds cannot run target tests
    std::vector<std::string> steps; // e.g. configure/build/package
    bool operator==(const CrossPlan& o) const;
};

struct PlanIssue {
    std::string code;     // stable machine code, e.g. "unknown-target"
    std::string message;
    bool blocking = true;
};

// Named starting points: a profile template + suggested package kind.
struct ProfileTemplate {
    std::string id;
    std::string name;
    std::string description;
    TargetProfile profile;                  // id/name replaced on instantiate
    PackageKind suggestedPackage = PackageKind::Deb;
};
std::vector<ProfileTemplate> builtinTemplates();

struct ImportReport {
    int profilesAdded = 0, profilesSkipped = 0;
    int manifestsAdded = 0, manifestsSkipped = 0;
    int plansAdded = 0, plansSkipped = 0;
    Error error = Error::Ok;
};

struct ProfileFilter {
    std::optional<CpuKind> cpu;
    int minCores = 0;
    int minRamMb = 0;
    bool requireNeon = false;
    bool requireDotProd = false;
    bool requireFp16 = false;
    std::string text;  // substring on id/name/notes, case-insensitive
};

class Registry {
public:
    Error addProfile(const TargetProfile& p);
    Error updateProfile(const TargetProfile& p);
    Error removeProfile(const std::string& id);  // fails if referenced
    const TargetProfile* profile(const std::string& id) const;
    std::vector<TargetProfile> profiles() const;  // sorted by id
    std::size_t profileCount() const { return profiles_.size(); }

    Error addManifest(const PackageManifest& m);
    Error removeManifest(const std::string& id);
    const PackageManifest* manifest(const std::string& id) const;
    std::vector<PackageManifest> manifests() const;
    std::vector<PackageManifest> manifestsFor(const std::string& targetId) const;
    std::size_t manifestCount() const { return manifests_.size(); }

    Error addPlan(const CrossPlan& p);
    Error removePlan(const std::string& id);
    const CrossPlan* plan(const std::string& id) const;
    std::vector<CrossPlan> plans() const;
    std::size_t planCount() const { return plans_.size(); }

    // Cross-compile plan checks against this registry (model only).
    std::vector<PlanIssue> checkPlan(const CrossPlan& p) const;
    std::vector<PlanIssue> checkPlanById(const std::string& id) const;
    int blockingIssueCount() const;  // across all stored plans

    // Templates / presets.
    Error instantiateTemplate(const std::string& templateId,
                              const std::string& newId,
                              const std::string& newName);
    // Search across profiles, manifests and plans; returns "kind:id" hits.
    std::vector<std::string> search(const std::string& query) const;
    std::vector<TargetProfile> filterProfiles(const ProfileFilter& f) const;
    std::vector<TargetProfile> sortedProfiles(SortKey key,
                                              bool ascending = true) const;
    // Batch: remove profiles by id, returns count removed.
    int removeProfiles(const std::vector<std::string>& ids);

    // Import/export (line format) + codec (checksummed).
    std::string exportText() const;
    ImportReport importText(const std::string& text, MergePolicy policy);
    std::string encode() const;
    Error decode(const std::string& data);  // replaces contents on success

    std::string reportText() const;
    std::string reportCsv() const;
    std::string reportMarkdown() const;
    bool operator==(const Registry& o) const {
        return profiles_ == o.profiles_ && manifests_ == o.manifests_ &&
               plans_ == o.plans_;
    }

private:
    std::map<std::string, TargetProfile, std::less<>> profiles_;
    std::map<std::string, PackageManifest, std::less<>> manifests_;
    std::map<std::string, CrossPlan, std::less<>> plans_;
};

Registry demoRegistry();
// 7 demo values: profiles, manifests, plans, search hits for "pi",
// blocking plan issues, templates, codec round-trip ok (1/0).
std::vector<double> demoValues();

}  // namespace lumen::arm64pi
