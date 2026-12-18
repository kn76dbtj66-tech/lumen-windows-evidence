#include "lumen/arm64pi/arm64pi.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

namespace lumen::arm64pi {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool containsCi(const std::string& hay, const std::string& needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}
std::string join(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out += sep;
        out += v[i];
    }
    return out;
}
// Escape for the line format: \ -> \\, | -> \|, newline -> \n, comma -> \,
std::string esc(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '|' || c == ',' || c == ';') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else out += c;
    }
    return out;
}
std::string unesc(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            out += (n == 'n' ? '\n' : n);
        } else out += s[i];
    }
    return out;
}
// Split on unescaped sep, keeping escapes for unesc().
std::vector<std::string> splitEscaped(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) { cur += s[i]; cur += s[++i]; }
        else if (s[i] == sep) { out.push_back(cur); cur.clear(); }
        else cur += s[i];
    }
    out.push_back(cur);
    return out;
}
std::uint64_t fnv1a(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}
std::string hex64(std::uint64_t v) {
    const char* d = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) { out[static_cast<std::size_t>(i)] = d[v & 0xf]; v >>= 4; }
    return out;
}
bool parseInt(const std::string& s, int& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        int v = std::stoi(s, &used);
        if (used != s.size()) return false;
        out = v;
        return true;
    } catch (...) { return false; }
}
bool parseBool(const std::string& s, bool& out) {
    if (s == "1") { out = true; return true; }
    if (s == "0") { out = false; return true; }
    return false;
}
std::string boolStr(bool b) { return b ? "1" : "0"; }
bool validId(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (char c : id)
        if (!std::islower(static_cast<unsigned char>(c)) &&
            !std::isdigit(static_cast<unsigned char>(c)) && c != '-' && c != '_')
            return false;
    return true;
}

}  // namespace

std::string toString(CpuKind k) {
    switch (k) {
        case CpuKind::CortexA76: return "cortex-a76";
        case CpuKind::CortexA72: return "cortex-a72";
        case CpuKind::CortexA55: return "cortex-a55";
        case CpuKind::GenericAarch64: return "generic-aarch64";
    }
    return "generic-aarch64";
}
std::string toString(PackageKind k) {
    switch (k) {
        case PackageKind::Deb: return "deb";
        case PackageKind::AppImage: return "appimage";
        case PackageKind::Tarball: return "tarball";
    }
    return "tarball";
}
std::string toString(OptLevel o) {
    switch (o) {
        case OptLevel::Debug: return "debug";
        case OptLevel::O2: return "o2";
        case OptLevel::O3: return "o3";
        case OptLevel::Os: return "os";
    }
    return "o2";
}
std::string toString(MergePolicy p) {
    switch (p) {
        case MergePolicy::SkipExisting: return "skip";
        case MergePolicy::ReplaceExisting: return "replace";
        case MergePolicy::FailOnDuplicate: return "fail";
    }
    return "skip";
}
std::string toString(Error e) {
    switch (e) {
        case Error::Ok: return "ok";
        case Error::EmptyId: return "empty-id";
        case Error::InvalidName: return "invalid-name";
        case Error::DuplicateId: return "duplicate-id";
        case Error::UnknownProfile: return "unknown-profile";
        case Error::UnknownManifest: return "unknown-manifest";
        case Error::UnknownPlan: return "unknown-plan";
        case Error::UnknownTemplate: return "unknown-template";
        case Error::InvalidCores: return "invalid-cores";
        case Error::InvalidRam: return "invalid-ram";
        case Error::InvalidClock: return "invalid-clock";
        case Error::InvalidTriple: return "invalid-triple";
        case Error::InvalidMarch: return "invalid-march";
        case Error::MissingNeon: return "missing-neon";
        case Error::CapabilityConflict: return "capability-conflict";
        case Error::InvalidVersion: return "invalid-version";
        case Error::EmptyManifest: return "empty-manifest";
        case Error::DuplicateFile: return "duplicate-file";
        case Error::InvalidFilePath: return "invalid-file-path";
        case Error::MissingEntryPoint: return "missing-entry-point";
        case Error::MissingDependency: return "missing-dependency";
        case Error::InvalidFileSize: return "invalid-file-size";
        case Error::InvalidJobs: return "invalid-jobs";
        case Error::ParseError: return "parse-error";
        case Error::ChecksumMismatch: return "checksum-mismatch";
        case Error::NotFound: return "not-found";
    }
    return "parse-error";
}
std::optional<CpuKind> cpuKindFromString(const std::string& s) {
    std::string v = lower(trim(s));
    if (v == "cortex-a76" || v == "a76") return CpuKind::CortexA76;
    if (v == "cortex-a72" || v == "a72") return CpuKind::CortexA72;
    if (v == "cortex-a55" || v == "a55") return CpuKind::CortexA55;
    if (v == "generic-aarch64" || v == "generic" || v == "aarch64")
        return CpuKind::GenericAarch64;
    return std::nullopt;
}
std::optional<PackageKind> packageKindFromString(const std::string& s) {
    std::string v = lower(trim(s));
    if (v == "deb") return PackageKind::Deb;
    if (v == "appimage") return PackageKind::AppImage;
    if (v == "tarball" || v == "tar" || v == "tgz") return PackageKind::Tarball;
    return std::nullopt;
}
std::optional<OptLevel> optLevelFromString(const std::string& s) {
    std::string v = lower(trim(s));
    if (v == "debug" || v == "o0") return OptLevel::Debug;
    if (v == "o2") return OptLevel::O2;
    if (v == "o3") return OptLevel::O3;
    if (v == "os") return OptLevel::Os;
    return std::nullopt;
}
std::optional<MergePolicy> mergePolicyFromString(const std::string& s) {
    std::string v = lower(trim(s));
    if (v == "skip") return MergePolicy::SkipExisting;
    if (v == "replace") return MergePolicy::ReplaceExisting;
    if (v == "fail") return MergePolicy::FailOnDuplicate;
    return std::nullopt;
}

int Capabilities::featureCount() const {
    return (neon ? 1 : 0) + (fp16 ? 1 : 0) + (dotProd ? 1 : 0) +
           (crc32 ? 1 : 0) + (crypto ? 1 : 0) + (lse ? 1 : 0) +
           (rcpc ? 1 : 0) + (sve ? 1 : 0);
}
std::vector<std::string> Capabilities::marchExtensions() const {
    std::vector<std::string> out;
    if (crc32) out.push_back("crc");
    if (fp16) out.push_back("fp16");
    if (dotProd) out.push_back("dotprod");
    if (crypto) out.push_back("crypto");
    if (lse) out.push_back("lse");
    if (rcpc) out.push_back("rcpc");
    if (sve) out.push_back("sve");
    if (!neon) out.push_back("nosimd");
    return out;
}
bool Capabilities::operator==(const Capabilities& o) const {
    return neon == o.neon && fp16 == o.fp16 && dotProd == o.dotProd &&
           crc32 == o.crc32 && crypto == o.crypto && lse == o.lse &&
           rcpc == o.rcpc && sve == o.sve;
}

int TargetProfile::perfScore() const {
    int perCore = cpu == CpuKind::CortexA76 ? 100
                : cpu == CpuKind::CortexA72 ? 70
                : cpu == CpuKind::CortexA55 ? 45 : 60;
    return cores * perCore * clockMhz / 1000 + caps.featureCount() * 10;
}
std::string TargetProfile::effectiveMtune() const {
    if (!mtune.empty()) return mtune;
    return cpu == CpuKind::GenericAarch64 ? "generic" : toString(cpu);
}
std::string TargetProfile::marchFlag() const {
    std::string out = march;
    for (const auto& e : caps.marchExtensions()) out += "+" + e;
    return out;
}
std::vector<std::string> TargetProfile::compilerFlags(OptLevel level) const {
    std::vector<std::string> f;
    f.push_back("-march=" + marchFlag());
    f.push_back("-mtune=" + effectiveMtune());
    switch (level) {
        case OptLevel::Debug: f.push_back("-O0"); f.push_back("-g"); break;
        case OptLevel::O2: f.push_back("-O2"); break;
        case OptLevel::O3: f.push_back("-O3"); break;
        case OptLevel::Os: f.push_back("-Os"); break;
    }
    if (caps.neon) f.push_back("-DLUMEN_NEON=1");
    if (caps.dotProd) f.push_back("-DLUMEN_NEON_DOTPROD=1");
    if (caps.fp16) f.push_back("-DLUMEN_FP16=1");
    if (pie) f.push_back("-fPIE");
    if (lto && level != OptLevel::Debug) f.push_back("-flto");
    f.push_back("-Wall");
    return f;
}
std::string TargetProfile::flagString(OptLevel level) const {
    return join(compilerFlags(level), " ");
}
bool TargetProfile::operator==(const TargetProfile& o) const {
    return id == o.id && name == o.name && cpu == o.cpu && cores == o.cores &&
           ramMb == o.ramMb && clockMhz == o.clockMhz && triple == o.triple &&
           march == o.march && mtune == o.mtune && caps == o.caps &&
           opt == o.opt && lto == o.lto && pie == o.pie && notes == o.notes;
}

Error validateProfile(const TargetProfile& p) {
    if (p.id.empty()) return Error::EmptyId;
    if (!validId(p.id)) return Error::InvalidName;
    if (trim(p.name).empty()) return Error::InvalidName;
    if (p.cores < 1 || p.cores > 64) return Error::InvalidCores;
    if (p.ramMb < 256 || p.ramMb > 1048576) return Error::InvalidRam;
    if (p.clockMhz < 100 || p.clockMhz > 6000) return Error::InvalidClock;
    if (p.triple.find("aarch64") == std::string::npos) return Error::InvalidTriple;
    if (p.march.rfind("armv8", 0) != 0 && p.march.rfind("armv9", 0) != 0)
        return Error::InvalidMarch;
    // Cortex-A76/A72/A55 always ship NEON; fp16/dotprod imply NEON.
    if (p.cpu != CpuKind::GenericAarch64 && !p.caps.neon) return Error::MissingNeon;
    if ((p.caps.fp16 || p.caps.dotProd) && !p.caps.neon)
        return Error::CapabilityConflict;
    if (p.caps.sve && p.cpu != CpuKind::GenericAarch64)
        return Error::CapabilityConflict;  // A76/A72/A55 have no SVE
    return Error::Ok;
}

int PackageManifest::totalSizeKb() const {
    int t = 0;
    for (const auto& f : files) t += f.sizeKb;
    return t;
}
int PackageManifest::executableCount() const {
    int n = 0;
    for (const auto& f : files) if (f.executable) ++n;
    return n;
}
bool PackageManifest::hasFile(const std::string& path) const {
    for (const auto& f : files) if (f.path == path) return true;
    return false;
}
bool PackageManifest::operator==(const PackageManifest& o) const {
    return id == o.id && name == o.name && kind == o.kind &&
           targetId == o.targetId && version == o.version &&
           architecture == o.architecture && maintainer == o.maintainer &&
           description == o.description && files == o.files &&
           dependencies == o.dependencies;
}
bool isValidVersion(const std::string& v) {
    auto parts = split(v, '.');
    if (parts.size() != 3) return false;
    for (const auto& p : parts) {
        if (p.empty() || p.size() > 5) return false;
        for (char c : p) if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}
Error validateManifest(const PackageManifest& m) {
    if (m.id.empty()) return Error::EmptyId;
    if (!validId(m.id) || trim(m.name).empty()) return Error::InvalidName;
    if (!isValidVersion(m.version)) return Error::InvalidVersion;
    if (m.architecture != "arm64" && m.architecture != "aarch64")
        return Error::InvalidTriple;
    if (m.files.empty()) return Error::EmptyManifest;
    std::set<std::string, std::less<>> seen;
    for (const auto& f : m.files) {
        if (!seen.insert(f.path).second) return Error::DuplicateFile;
        if (f.sizeKb < 0) return Error::InvalidFileSize;
        if (f.path.empty() || f.path.find("..") != std::string::npos)
            return Error::InvalidFilePath;
        if (m.kind == PackageKind::Deb) {
            if (f.path.rfind("/usr/", 0) != 0 && f.path.rfind("/opt/", 0) != 0 &&
                f.path.rfind("/etc/", 0) != 0)
                return Error::InvalidFilePath;
        } else if (!f.path.empty() && f.path[0] == '/') {
            return Error::InvalidFilePath;  // AppImage/tarball paths are relative
        }
    }
    if (m.kind == PackageKind::AppImage && !m.hasFile("AppRun"))
        return Error::MissingEntryPoint;
    if (m.executableCount() == 0) return Error::MissingEntryPoint;
    if (m.kind == PackageKind::Deb && m.dependencies.empty())
        return Error::MissingDependency;
    return Error::Ok;
}
bool CrossPlan::operator==(const CrossPlan& o) const {
    return id == o.id && name == o.name && targetId == o.targetId &&
           hostTriple == o.hostTriple && compiler == o.compiler &&
           sysroot == o.sysroot && parallelJobs == o.parallelJobs &&
           ccache == o.ccache && runTestsOnTarget == o.runTestsOnTarget &&
           steps == o.steps;
}

std::vector<ProfileTemplate> builtinTemplates() {
    std::vector<ProfileTemplate> out;
    {
        ProfileTemplate t;
        t.id = "pi5-console"; t.name = "Raspberry Pi 5 console";
        t.description = "Cortex-A76 quad, 8 GB, NEON+fp16+dotprod, deb package";
        t.suggestedPackage = PackageKind::Deb;
        auto& p = t.profile;
        p.id = "pi5"; p.name = "Raspberry Pi 5";
        p.cpu = CpuKind::CortexA76; p.cores = 4; p.ramMb = 8192;
        p.clockMhz = 2400; p.march = "armv8.2-a"; p.mtune = "cortex-a76";
        p.caps = Capabilities{true, true, true, true, true, true, true, false};
        p.opt = OptLevel::O3; p.lto = true;
        p.notes = "Pi 5 lighting console target";
        out.push_back(t);
    }
    {
        ProfileTemplate t;
        t.id = "pi4-console"; t.name = "Raspberry Pi 4 console";
        t.description = "Cortex-A72 quad, 4 GB, NEON+crc, AppImage package";
        t.suggestedPackage = PackageKind::AppImage;
        auto& p = t.profile;
        p.id = "pi4"; p.name = "Raspberry Pi 4";
        p.cpu = CpuKind::CortexA72; p.cores = 4; p.ramMb = 4096;
        p.clockMhz = 1800; p.march = "armv8-a"; p.mtune = "cortex-a72";
        p.caps = Capabilities{true, false, false, true, true, false, false, false};
        p.opt = OptLevel::O2;
        p.notes = "Pi 4 fallback target";
        out.push_back(t);
    }
    {
        ProfileTemplate t;
        t.id = "generic-arm64"; t.name = "Generic aarch64";
        t.description = "Baseline armv8-a + NEON + crc, tarball package";
        t.suggestedPackage = PackageKind::Tarball;
        auto& p = t.profile;
        p.id = "generic-aarch64"; p.name = "Generic aarch64";
        p.cpu = CpuKind::GenericAarch64; p.cores = 8; p.ramMb = 16384;
        p.clockMhz = 2000; p.march = "armv8-a";
        p.caps = Capabilities{true, false, false, true, false, false, false, false};
        p.opt = OptLevel::O2;
        p.notes = "Any arm64 Linux board or VM";
        out.push_back(t);
    }
    {
        ProfileTemplate t;
        t.id = "efficiency-node"; t.name = "Efficiency node";
        t.description = "Cortex-A55, small RAM, size-optimised build";
        t.suggestedPackage = PackageKind::Tarball;
        auto& p = t.profile;
        p.id = "a55-node"; p.name = "Cortex-A55 node";
        p.cpu = CpuKind::CortexA55; p.cores = 4; p.ramMb = 2048;
        p.clockMhz = 1800; p.march = "armv8.2-a"; p.mtune = "cortex-a55";
        p.caps = Capabilities{true, true, true, true, false, true, false, false};
        p.opt = OptLevel::Os;
        p.notes = "Low-power satellite node";
        out.push_back(t);
    }
    return out;
}

Error Registry::addProfile(const TargetProfile& p) {
    if (Error e = validateProfile(p); e != Error::Ok) return e;
    if (profiles_.count(p.id)) return Error::DuplicateId;
    profiles_.emplace(p.id, p);
    return Error::Ok;
}
Error Registry::updateProfile(const TargetProfile& p) {
    if (Error e = validateProfile(p); e != Error::Ok) return e;
    auto it = profiles_.find(p.id);
    if (it == profiles_.end()) return Error::UnknownProfile;
    it->second = p;
    return Error::Ok;
}
Error Registry::removeProfile(const std::string& id) {
    auto it = profiles_.find(id);
    if (it == profiles_.end()) return Error::UnknownProfile;
    for (const auto& [mid, m] : manifests_)
        if (m.targetId == id) return Error::CapabilityConflict;  // referenced
    for (const auto& [pid, pl] : plans_)
        if (pl.targetId == id) return Error::CapabilityConflict;
    profiles_.erase(it);
    return Error::Ok;
}
const TargetProfile* Registry::profile(const std::string& id) const {
    auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}
std::vector<TargetProfile> Registry::profiles() const {
    std::vector<TargetProfile> out;
    for (const auto& [id, p] : profiles_) out.push_back(p);
    return out;
}
Error Registry::addManifest(const PackageManifest& m) {
    if (Error e = validateManifest(m); e != Error::Ok) return e;
    if (!profiles_.count(m.targetId)) return Error::UnknownProfile;
    if (manifests_.count(m.id)) return Error::DuplicateId;
    manifests_.emplace(m.id, m);
    return Error::Ok;
}
Error Registry::removeManifest(const std::string& id) {
    return manifests_.erase(std::string(id)) ? Error::Ok : Error::UnknownManifest;
}
const PackageManifest* Registry::manifest(const std::string& id) const {
    auto it = manifests_.find(id);
    return it == manifests_.end() ? nullptr : &it->second;
}
std::vector<PackageManifest> Registry::manifests() const {
    std::vector<PackageManifest> out;
    for (const auto& [id, m] : manifests_) out.push_back(m);
    return out;
}
std::vector<PackageManifest> Registry::manifestsFor(const std::string& targetId) const {
    std::vector<PackageManifest> out;
    for (const auto& [id, m] : manifests_)
        if (m.targetId == targetId) out.push_back(m);
    return out;
}
Error Registry::addPlan(const CrossPlan& p) {
    if (p.id.empty()) return Error::EmptyId;
    if (!validId(p.id) || trim(p.name).empty()) return Error::InvalidName;
    if (p.parallelJobs < 1 || p.parallelJobs > 64) return Error::InvalidJobs;
    if (plans_.count(p.id)) return Error::DuplicateId;
    plans_.emplace(p.id, p);  // unknown target is a checkPlan issue, storable
    return Error::Ok;
}
Error Registry::removePlan(const std::string& id) {
    return plans_.erase(std::string(id)) ? Error::Ok : Error::UnknownPlan;
}
const CrossPlan* Registry::plan(const std::string& id) const {
    auto it = plans_.find(id);
    return it == plans_.end() ? nullptr : &it->second;
}
std::vector<CrossPlan> Registry::plans() const {
    std::vector<CrossPlan> out;
    for (const auto& [id, p] : plans_) out.push_back(p);
    return out;
}

std::vector<PlanIssue> Registry::checkPlan(const CrossPlan& p) const {
    std::vector<PlanIssue> issues;
    const TargetProfile* target = profile(p.targetId);
    if (!target)
        issues.push_back({"unknown-target", "target profile not in registry", true});
    bool cross = target && p.hostTriple != target->triple;
    if (target && !cross)
        issues.push_back({"native-build", "host triple equals target triple", false});
    if (cross && p.compiler.find("aarch64") == std::string::npos)
        issues.push_back({"compiler-not-cross",
                          "compiler name does not mention aarch64", true});
    if (cross && p.sysroot.empty())
        issues.push_back({"missing-sysroot", "cross build needs a sysroot", true});
    if (p.parallelJobs < 1 || p.parallelJobs > 64)
        issues.push_back({"invalid-jobs", "parallel jobs out of range", true});
    if (target && p.parallelJobs > target->cores * 4)
        issues.push_back({"jobs-exceed-target",
                          "jobs far exceed target cores (host build only)", false});
    if (p.steps.empty()) {
        issues.push_back({"empty-steps", "plan has no steps", true});
    } else {
        auto has = [&](const std::string& kw) {
            for (const auto& s : p.steps) if (containsCi(s, kw)) return true;
            return false;
        };
        if (!has("configure")) issues.push_back({"missing-configure", "no configure step", true});
        if (!has("build")) issues.push_back({"missing-build", "no build step", true});
        if (!has("package")) issues.push_back({"missing-package", "no package step", false});
    }
    if (cross && p.runTestsOnTarget)
        issues.push_back({"target-tests-cross",
                          "cannot run aarch64 tests on the cross host", true});
    if (target && manifestsFor(target->id).empty())
        issues.push_back({"no-manifest", "no package manifest for target", false});
    return issues;
}
std::vector<PlanIssue> Registry::checkPlanById(const std::string& id) const {
    const CrossPlan* p = plan(id);
    if (!p) return {{"unknown-plan", "plan not in registry", true}};
    return checkPlan(*p);
}
int Registry::blockingIssueCount() const {
    int n = 0;
    for (const auto& [id, p] : plans_)
        for (const auto& i : checkPlan(p)) if (i.blocking) ++n;
    return n;
}

Error Registry::instantiateTemplate(const std::string& templateId,
                                    const std::string& newId,
                                    const std::string& newName) {
    for (const auto& t : builtinTemplates()) {
        if (t.id != templateId) continue;
        TargetProfile p = t.profile;
        p.id = newId;
        if (!newName.empty()) p.name = newName;
        return addProfile(p);
    }
    return Error::UnknownTemplate;
}

std::vector<std::string> Registry::search(const std::string& query) const {
    std::vector<std::string> hits;
    if (trim(query).empty()) return hits;
    for (const auto& [id, p] : profiles_)
        if (containsCi(p.id, query) || containsCi(p.name, query) ||
            containsCi(p.notes, query) || containsCi(toString(p.cpu), query))
            hits.push_back("profile:" + id);
    for (const auto& [id, m] : manifests_)
        if (containsCi(m.id, query) || containsCi(m.name, query) ||
            containsCi(toString(m.kind), query) || containsCi(m.description, query))
            hits.push_back("manifest:" + id);
    for (const auto& [id, p] : plans_)
        if (containsCi(p.id, query) || containsCi(p.name, query) ||
            containsCi(p.compiler, query))
            hits.push_back("plan:" + id);
    return hits;
}
std::vector<TargetProfile> Registry::filterProfiles(const ProfileFilter& f) const {
    std::vector<TargetProfile> out;
    for (const auto& p : profiles()) {
        if (f.cpu && p.cpu != *f.cpu) continue;
        if (p.cores < f.minCores || p.ramMb < f.minRamMb) continue;
        if (f.requireNeon && !p.caps.neon) continue;
        if (f.requireDotProd && !p.caps.dotProd) continue;
        if (f.requireFp16 && !p.caps.fp16) continue;
        if (!f.text.empty() && !containsCi(p.id + " " + p.name + " " + p.notes, f.text))
            continue;
        out.push_back(p);
    }
    return out;
}
std::vector<TargetProfile> Registry::sortedProfiles(SortKey key, bool ascending) const {
    auto out = profiles();
    auto less = [&](const TargetProfile& a, const TargetProfile& b) {
        switch (key) {
            case SortKey::Name: return a.name < b.name;
            case SortKey::Cores: return a.cores < b.cores;
            case SortKey::Ram: return a.ramMb < b.ramMb;
            case SortKey::Clock: return a.clockMhz < b.clockMhz;
            case SortKey::PerfScore: return a.perfScore() < b.perfScore();
        }
        return a.id < b.id;
    };
    std::stable_sort(out.begin(), out.end(),
                     [&](const TargetProfile& a, const TargetProfile& b) {
                         return ascending ? less(a, b) : less(b, a);
                     });
    return out;
}
int Registry::removeProfiles(const std::vector<std::string>& ids) {
    int n = 0;
    for (const auto& id : ids) if (removeProfile(id) == Error::Ok) ++n;
    return n;
}

std::string Registry::exportText() const {
    std::ostringstream os;
    os << "# lumen arm64pi export v1 (model data only)\n";
    for (const auto& [id, p] : profiles_) {
        os << "profile|" << esc(p.id) << '|' << esc(p.name) << '|'
           << toString(p.cpu) << '|' << p.cores << '|' << p.ramMb << '|'
           << p.clockMhz << '|' << esc(p.triple) << '|' << esc(p.march)
           << '|' << esc(p.mtune) << '|'
           << boolStr(p.caps.neon) << ',' << boolStr(p.caps.fp16) << ','
           << boolStr(p.caps.dotProd) << ',' << boolStr(p.caps.crc32) << ','
           << boolStr(p.caps.crypto) << ',' << boolStr(p.caps.lse) << ','
           << boolStr(p.caps.rcpc) << ',' << boolStr(p.caps.sve) << '|'
           << toString(p.opt) << '|' << boolStr(p.lto) << '|' << boolStr(p.pie)
           << '|' << esc(p.notes) << '\n';
    }
    for (const auto& [id, m] : manifests_) {
        std::vector<std::string> deps, files;
        for (const auto& d : m.dependencies) deps.push_back(esc(d));
        for (const auto& f : m.files)
            files.push_back(esc(f.path) + ":" + std::to_string(f.sizeKb) + ":" +
                            boolStr(f.executable));
        os << "manifest|" << esc(m.id) << '|' << esc(m.name) << '|'
           << toString(m.kind) << '|' << esc(m.targetId) << '|' << m.version
           << '|' << esc(m.architecture) << '|' << esc(m.maintainer) << '|'
           << esc(m.description) << '|' << join(deps, ",") << '|'
           << join(files, ";") << '\n';
    }
    for (const auto& [id, p] : plans_) {
        std::vector<std::string> steps;
        for (const auto& s : p.steps) steps.push_back(esc(s));
        os << "plan|" << esc(p.id) << '|' << esc(p.name) << '|'
           << esc(p.targetId) << '|' << esc(p.hostTriple) << '|'
           << esc(p.compiler) << '|' << esc(p.sysroot) << '|'
           << p.parallelJobs << '|' << boolStr(p.ccache) << '|'
           << boolStr(p.runTestsOnTarget) << '|' << join(steps, ",") << '\n';
    }
    return os.str();
}

ImportReport Registry::importText(const std::string& text, MergePolicy policy) {
    ImportReport rep;
    Registry staging = *this;  // atomic: commit only on full success
    auto applyProfile = [&](const TargetProfile& p) -> Error {
        if (staging.profile(p.id)) {
            if (policy == MergePolicy::SkipExisting) { ++rep.profilesSkipped; return Error::Ok; }
            if (policy == MergePolicy::FailOnDuplicate) return Error::DuplicateId;
            ++rep.profilesAdded;
            return staging.updateProfile(p);
        }
        ++rep.profilesAdded;
        return staging.addProfile(p);
    };
    // Manifests/plans may reference profiles defined later in the file, so
    // collect them and apply after all profile lines are processed.
    std::vector<PackageManifest> pendingManifests;
    std::vector<CrossPlan> pendingPlans;
    for (const auto& rawLine : split(text, '\n')) {
        std::string line = trim(rawLine);
        if (line.empty() || line[0] == '#') continue;
        auto f = splitEscaped(line, '|');
        if (f.empty()) { rep.error = Error::ParseError; return rep; }
        if (f[0] == "profile") {
            if (f.size() != 15) { rep.error = Error::ParseError; return rep; }
            TargetProfile p;
            p.id = unesc(f[1]); p.name = unesc(f[2]);
            auto cpu = cpuKindFromString(f[3]);
            auto opt = optLevelFromString(f[11]);
            auto caps = split(f[10], ',');
            bool lto = false, pie = false;
            if (!cpu || !opt || caps.size() != 8 ||
                !parseInt(f[4], p.cores) || !parseInt(f[5], p.ramMb) ||
                !parseInt(f[6], p.clockMhz) || !parseBool(f[12], lto) ||
                !parseBool(f[13], pie)) { rep.error = Error::ParseError; return rep; }
            bool* capFields[8] = {&p.caps.neon, &p.caps.fp16, &p.caps.dotProd,
                                  &p.caps.crc32, &p.caps.crypto, &p.caps.lse,
                                  &p.caps.rcpc, &p.caps.sve};
            for (int i = 0; i < 8; ++i)
                if (!parseBool(caps[static_cast<std::size_t>(i)], *capFields[i])) {
                    rep.error = Error::ParseError; return rep;
                }
            p.cpu = *cpu; p.opt = *opt; p.lto = lto; p.pie = pie;
            p.triple = unesc(f[7]); p.march = unesc(f[8]); p.mtune = unesc(f[9]);
            p.notes = unesc(f[14]);
            if (Error e = applyProfile(p); e != Error::Ok) { rep.error = e; return rep; }
        } else if (f[0] == "manifest") {
            if (f.size() != 11) { rep.error = Error::ParseError; return rep; }
            PackageManifest m;
            m.id = unesc(f[1]); m.name = unesc(f[2]);
            auto kind = packageKindFromString(f[3]);
            if (!kind) { rep.error = Error::ParseError; return rep; }
            m.kind = *kind; m.targetId = unesc(f[4]); m.version = f[5];
            m.architecture = unesc(f[6]); m.maintainer = unesc(f[7]);
            m.description = unesc(f[8]);
            if (!f[9].empty())
                for (const auto& d : splitEscaped(f[9], ','))
                    m.dependencies.push_back(unesc(d));
            if (!f[10].empty())
                for (const auto& entry : splitEscaped(f[10], ';')) {
                    auto parts = split(entry, ':');
                    PackageFile pf;
                    bool exec = false;
                    if (parts.size() != 3 || !parseInt(parts[1], pf.sizeKb) ||
                        !parseBool(parts[2], exec)) {
                        rep.error = Error::ParseError; return rep;
                    }
                    pf.path = unesc(parts[0]); pf.executable = exec;
                    m.files.push_back(pf);
                }
            pendingManifests.push_back(m);
        } else if (f[0] == "plan") {
            if (f.size() != 11) { rep.error = Error::ParseError; return rep; }
            CrossPlan p;
            p.id = unesc(f[1]); p.name = unesc(f[2]); p.targetId = unesc(f[3]);
            p.hostTriple = unesc(f[4]); p.compiler = unesc(f[5]);
            p.sysroot = unesc(f[6]);
            if (!parseInt(f[7], p.parallelJobs) ||
                !parseBool(f[8], p.ccache) ||
                !parseBool(f[9], p.runTestsOnTarget)) {
                rep.error = Error::ParseError; return rep;
            }
            if (!f[10].empty())
                for (const auto& s : splitEscaped(f[10], ','))
                    p.steps.push_back(unesc(s));
            pendingPlans.push_back(p);
        } else {
            rep.error = Error::ParseError;
            return rep;
        }
    }
    for (const auto& m : pendingManifests) {
        if (staging.manifest(m.id)) {
            if (policy == MergePolicy::SkipExisting) { ++rep.manifestsSkipped; continue; }
            if (policy == MergePolicy::FailOnDuplicate) {
                rep.error = Error::DuplicateId; return rep;
            }
            staging.removeManifest(m.id);
        }
        if (Error e = staging.addManifest(m); e != Error::Ok) { rep.error = e; return rep; }
        ++rep.manifestsAdded;
    }
    for (const auto& p : pendingPlans) {
        if (staging.plan(p.id)) {
            if (policy == MergePolicy::SkipExisting) { ++rep.plansSkipped; continue; }
            if (policy == MergePolicy::FailOnDuplicate) {
                rep.error = Error::DuplicateId; return rep;
            }
            staging.removePlan(p.id);
        }
        if (Error e = staging.addPlan(p); e != Error::Ok) { rep.error = e; return rep; }
        ++rep.plansAdded;
    }
    *this = staging;
    return rep;
}

std::string Registry::encode() const {
    std::string body = exportText();
    return "ARM64PI1\n" + body + "checksum|" + hex64(fnv1a(body)) + "\n";
}
Error Registry::decode(const std::string& data) {
    const std::string header = "ARM64PI1\n";
    if (data.rfind(header, 0) != 0) return Error::ParseError;
    std::size_t pos = data.rfind("checksum|");
    if (pos == std::string::npos || pos < header.size()) return Error::ParseError;
    std::string body = data.substr(header.size(), pos - header.size());
    std::string sum = trim(data.substr(pos + 9));
    if (sum != hex64(fnv1a(body))) return Error::ChecksumMismatch;
    Registry fresh;
    ImportReport rep = fresh.importText(body, MergePolicy::FailOnDuplicate);
    if (rep.error != Error::Ok) return rep.error;
    *this = fresh;
    return Error::Ok;
}

std::string Registry::reportText() const {
    std::ostringstream os;
    os << "ARM64 profiles: " << profiles_.size()
       << " manifests: " << manifests_.size() << " plans: " << plans_.size()
       << " blocking issues: " << blockingIssueCount() << "\n";
    for (const auto& [id, p] : profiles_)
        os << "- " << id << " " << p.name << " " << toString(p.cpu) << " x"
           << p.cores << " " << p.ramMb << "MB " << p.flagString(p.opt) << "\n";
    for (const auto& [id, m] : manifests_)
        os << "- " << id << " " << toString(m.kind) << " " << m.name << " "
           << m.version << " " << m.architecture << " " << m.totalSizeKb()
           << "KB deps=" << m.dependencies.size() << "\n";
    return os.str();
}
std::string Registry::reportCsv() const {
    std::ostringstream os;
    os << "id,name,cpu,cores,ram_mb,clock_mhz,march,perf\n";
    for (const auto& [id, p] : profiles_)
        os << id << ',' << p.name << ',' << toString(p.cpu) << ',' << p.cores
           << ',' << p.ramMb << ',' << p.clockMhz << ',' << p.marchFlag()
           << ',' << p.perfScore() << "\n";
    return os.str();
}
std::string Registry::reportMarkdown() const {
    std::ostringstream os;
    os << "| Profile | CPU | Cores | RAM MB | march | Perf |\n"
          "|---|---|---|---|---|---|\n";
    for (const auto& [id, p] : profiles_)
        os << "| " << id << " | " << toString(p.cpu) << " | " << p.cores
           << " | " << p.ramMb << " | " << p.marchFlag() << " | "
           << p.perfScore() << " |\n";
    return os.str();
}

Registry demoRegistry() {
    Registry r;
    for (const auto& t : builtinTemplates())
        r.instantiateTemplate(t.id, t.profile.id, t.profile.name);
    {
        PackageManifest m;
        m.id = "lumen-pi5-deb"; m.name = "lumen"; m.kind = PackageKind::Deb;
        m.targetId = "pi5"; m.version = "1.0.0";
        m.maintainer = "Claudio Studio (demo)";
        m.description = "LUMEN lighting console for Raspberry Pi 5 (demo)";
        m.files = {{"/usr/bin/lumen", 18432, true},
                   {"/usr/lib/lumen/liblumen_core.so", 9216, false},
                   {"/usr/share/applications/lumen.desktop", 2, false},
                   {"/usr/share/lumen/fixtures.json", 512, false}};
        m.dependencies = {"libqt6core6 (>= 6.5)", "libqt6quick6 (>= 6.5)",
                          "libc6 (>= 2.36)"};
        r.addManifest(m);
    }
    {
        PackageManifest m;
        m.id = "lumen-pi4-appimage"; m.name = "lumen";
        m.kind = PackageKind::AppImage; m.targetId = "pi4";
        m.version = "1.0.0"; m.maintainer = "Claudio Studio (demo)";
        m.description = "LUMEN AppImage for Raspberry Pi 4 (demo)";
        m.files = {{"AppRun", 64, true},
                   {"usr/bin/lumen", 17408, true},
                   {"usr/lib/libQt6Core.so.6", 6144, false},
                   {"lumen.desktop", 2, false}};
        m.dependencies = {"libfuse2"};
        r.addManifest(m);
    }
    {
        PackageManifest m;
        m.id = "lumen-generic-tarball"; m.name = "lumen";
        m.kind = PackageKind::Tarball; m.targetId = "generic-aarch64";
        m.version = "1.0.0"; m.maintainer = "Claudio Studio (demo)";
        m.description = "LUMEN tarball for generic aarch64 (demo)";
        m.files = {{"lumen-1.0.0/bin/lumen", 16384, true},
                   {"lumen-1.0.0/README.md", 8, false},
                   {"lumen-1.0.0/share/fixtures.json", 512, false}};
        r.addManifest(m);
    }
    {
        CrossPlan p;
        p.id = "cross-pi5"; p.name = "Cross-compile for Pi 5";
        p.targetId = "pi5"; p.hostTriple = "x86_64-linux-gnu";
        p.compiler = "aarch64-linux-gnu-g++";
        p.sysroot = "/opt/sysroot-pi5";  // model path only, never accessed
        p.parallelJobs = 8; p.ccache = true;
        p.steps = {"configure cmake toolchain", "build release",
                   "package deb", "verify checksum"};
        r.addPlan(p);
    }
    {
        CrossPlan p;
        p.id = "native-pi5"; p.name = "Native build on Pi 5";
        p.targetId = "pi5"; p.hostTriple = "aarch64-linux-gnu";
        p.compiler = "g++"; p.sysroot = "";
        p.parallelJobs = 4; p.runTestsOnTarget = true;
        p.steps = {"configure cmake", "build release", "run tests",
                   "package deb"};
        r.addPlan(p);
    }
    return r;
}

std::vector<double> demoValues() {
    Registry r = demoRegistry();
    Registry back;
    bool codecOk = back.decode(r.encode()) == Error::Ok && back == r;
    return {static_cast<double>(r.profileCount()),
            static_cast<double>(r.manifestCount()),
            static_cast<double>(r.planCount()),
            static_cast<double>(r.search("pi").size()),
            static_cast<double>(r.blockingIssueCount()),
            static_cast<double>(builtinTemplates().size()),
            codecOk ? 1.0 : 0.0};
}

}  // namespace lumen::arm64pi
