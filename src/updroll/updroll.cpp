#include "lumen/updroll/updroll.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>

namespace lumen::updroll {
namespace {

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool hasControl(std::string_view text) {
    for (char c : text)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) return true;
    return false;
}
bool validSlug(std::string_view text) {
    if (text.empty() || text.size() > 64) return false;
    auto alnum = [](char c) { return std::islower(static_cast<unsigned char>(c)) ||
                                     std::isdigit(static_cast<unsigned char>(c)); };
    if (!alnum(text.front())) return false;
    for (char c : text) if (!alnum(c) && c != '-' && c != '_') return false;
    return true;
}
double quantize(double v) { return std::round(v * 1000.0) / 1000.0; }
bool inUnit(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }

std::string escapeField(std::string_view text) {
    std::string out;
    for (char c : text) {
        switch (c) {
            case '%': out += "%25"; break;
            case '|': out += "%7C"; break;
            case ',': out += "%2C"; break;
            case '\n': out += "%0A"; break;
            case '\r': out += "%0D"; break;
            default: out += c;
        }
    }
    return out;
}
std::optional<std::string> unescapeField(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') { out += text[i]; continue; }
        if (i + 2 >= text.size()) return std::nullopt;
        const std::string code(text.substr(i + 1, 2));
        if (code == "25") out += '%';
        else if (code == "7C") out += '|';
        else if (code == "2C") out += ',';
        else if (code == "0A") out += '\n';
        else if (code == "0D") out += '\r';
        else return std::nullopt;
        i += 2;
    }
    return out;
}
std::vector<std::string> split(std::string_view text, char sep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = text.find(sep, start);
        if (pos == std::string_view::npos) { out.emplace_back(text.substr(start)); break; }
        out.emplace_back(text.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}
std::optional<long long> parseInt(std::string_view text) {
    if (text.empty() || text.size() > 12) return std::nullopt;
    long long value = 0;
    bool neg = false;
    std::size_t i = 0;
    if (text[0] == '-') { neg = true; i = 1; if (text.size() == 1) return std::nullopt; }
    for (; i < text.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(text[i]))) return std::nullopt;
        value = value * 10 + (text[i] - '0');
    }
    return neg ? -value : value;
}
std::string fnvHex(std::string_view text) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (char c : text) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ULL;
    }
    const char* digits = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) { out[static_cast<std::size_t>(i)] = digits[hash & 0xf]; hash >>= 4; }
    return out;
}
std::string csvField(const std::string& text) {
    if (text.find_first_of(",\"\n") == std::string::npos) return text;
    std::string out = "\"";
    for (char c : text) { if (c == '"') out += "\"\""; else out += c; }
    return out + "\"";
}
Package makeTemplate(std::string id, std::string name, std::string version,
                     Channel channel, std::vector<std::string> tags, int sizeMiB,
                     const char* checksum, double health) {
    Package p;
    p.id = std::move(id); p.name = std::move(name); p.version = std::move(version);
    p.description = "Synthetic factory update template, demo data only";
    p.channel = channel; p.source = Source::Synthetic; p.tags = std::move(tags);
    p.sizeMiB = sizeMiB; p.minFreeMiB = sizeMiB / 4;
    p.checksum = checksum; p.signatureVerified = true; p.healthScore = health;
    p.isTemplate = true; p.builtin = true;
    return p;
}

} // namespace

std::string slotName(Slot slot) {
    switch (slot) { case Slot::A: return "A"; case Slot::B: return "B"; default: return "none"; }
}
std::optional<Slot> parseSlot(std::string_view text) {
    const std::string t = lower(text);
    if (t == "a") return Slot::A;
    if (t == "b") return Slot::B;
    if (t == "none") return Slot::None;
    return std::nullopt;
}
Slot otherSlot(Slot slot) {
    if (slot == Slot::A) return Slot::B;
    if (slot == Slot::B) return Slot::A;
    return Slot::None;
}
std::string channelName(Channel channel) {
    switch (channel) {
        case Channel::Stable: return "stable";
        case Channel::Beta: return "beta";
        case Channel::Recovery: return "recovery";
    }
    return "stable";
}
std::optional<Channel> parseChannel(std::string_view text) {
    const std::string t = lower(text);
    if (t == "stable") return Channel::Stable;
    if (t == "beta") return Channel::Beta;
    if (t == "recovery") return Channel::Recovery;
    return std::nullopt;
}
std::string stateName(State state) {
    switch (state) {
        case State::Available: return "available";
        case State::Staged: return "staged";
        case State::Active: return "active";
        case State::Previous: return "previous";
        case State::Failed: return "failed";
        case State::Quarantined: return "quarantined";
    }
    return "available";
}
std::optional<State> parseState(std::string_view text) {
    const std::string t = lower(text);
    if (t == "available") return State::Available;
    if (t == "staged") return State::Staged;
    if (t == "active") return State::Active;
    if (t == "previous") return State::Previous;
    if (t == "failed") return State::Failed;
    if (t == "quarantined") return State::Quarantined;
    return std::nullopt;
}
std::string sourceName(Source source) {
    switch (source) {
        case Source::Synthetic: return "synthetic";
        case Source::RemovableMedia: return "removable-media";
        case Source::Imported: return "imported";
    }
    return "synthetic";
}
std::optional<Source> parseSource(std::string_view text) {
    const std::string t = lower(text);
    if (t == "synthetic") return Source::Synthetic;
    if (t == "removable-media") return Source::RemovableMedia;
    if (t == "imported") return Source::Imported;
    return std::nullopt;
}
std::string issueCodeName(IssueCode code) {
    switch (code) {
        case IssueCode::BadId: return "bad-id";
        case IssueCode::BadName: return "bad-name";
        case IssueCode::BadVersion: return "bad-version";
        case IssueCode::BadDescription: return "bad-description";
        case IssueCode::BadTag: return "bad-tag";
        case IssueCode::DuplicateTag: return "duplicate-tag";
        case IssueCode::TooManyTags: return "too-many-tags";
        case IssueCode::BadSize: return "bad-size";
        case IssueCode::BadMinFree: return "bad-min-free";
        case IssueCode::BadChecksum: return "bad-checksum";
        case IssueCode::HealthOutOfRange: return "health-out-of-range";
        case IssueCode::BootCounts: return "boot-counts";
        case IssueCode::DayOutOfRange: return "day-out-of-range";
        case IssueCode::UpdatedBeforeCreated: return "updated-before-created";
        case IssueCode::BuiltinNotTemplate: return "builtin-not-template";
        case IssueCode::ActiveWithoutSlot: return "active-without-slot";
        case IssueCode::SlotStateMismatch: return "slot-state-mismatch";
        case IssueCode::DuplicateId: return "duplicate-id";
        case IssueCode::DuplicateSlot: return "duplicate-slot";
    }
    return "unknown";
}

bool validVersion(std::string_view text) { return compareVersions(text, text).has_value(); }
std::optional<int> compareVersions(std::string_view a, std::string_view b) {
    auto parse = [](std::string_view text) -> std::optional<std::vector<long long>> {
        const auto parts = split(text, '.');
        if (parts.size() != 3) return std::nullopt;
        std::vector<long long> out;
        for (const std::string& part : parts) {
            if (part.empty() || part.size() > 4) return std::nullopt;
            if (part.size() > 1 && part[0] == '0') return std::nullopt;
            const auto value = parseInt(part);
            if (!value || *value < 0 || *value > 9999) return std::nullopt;
            out.push_back(*value);
        }
        return out;
    };
    const auto va = parse(a), vb = parse(b);
    if (!va || !vb) return std::nullopt;
    for (std::size_t i = 0; i < 3; ++i) {
        if ((*va)[i] < (*vb)[i]) return -1;
        if ((*va)[i] > (*vb)[i]) return 1;
    }
    return 0;
}
bool validChecksum(std::string_view text) {
    if (text.size() != 16) return false;
    for (char c : text)
        if (!std::isdigit(static_cast<unsigned char>(c)) && (c < 'a' || c > 'f')) return false;
    return true;
}

std::vector<Issue> validatePackage(const Package& p) {
    std::vector<Issue> issues;
    auto add = [&](IssueCode code, const char* field, const char* msg) {
        issues.push_back({code, field, msg});
    };
    if (!validSlug(p.id)) add(IssueCode::BadId, "id", "id must be a lowercase slug");
    if (p.name.empty() || p.name.size() > 80 || hasControl(p.name))
        add(IssueCode::BadName, "name", "name must be 1..80 chars without control chars");
    if (!validVersion(p.version)) add(IssueCode::BadVersion, "version", "version must be MAJOR.MINOR.PATCH");
    if (p.description.size() > 240 || hasControl(p.description))
        add(IssueCode::BadDescription, "description", "description must be <=240 chars");
    if (p.tags.size() > 16) add(IssueCode::TooManyTags, "tags", "at most 16 tags");
    std::set<std::string> seenTags;
    for (const std::string& tag : p.tags) {
        if (!validSlug(tag)) add(IssueCode::BadTag, "tags", "tags must be lowercase slugs");
        if (!seenTags.insert(tag).second) add(IssueCode::DuplicateTag, "tags", "duplicate tag");
    }
    if (p.sizeMiB < 1 || p.sizeMiB > 65536) add(IssueCode::BadSize, "sizeMiB", "sizeMiB in [1,65536]");
    if (p.minFreeMiB < 0 || p.minFreeMiB > 65536)
        add(IssueCode::BadMinFree, "minFreeMiB", "minFreeMiB in [0,65536]");
    if (!validChecksum(p.checksum)) add(IssueCode::BadChecksum, "checksum", "checksum must be 16 lowercase hex");
    if (!inUnit(p.healthScore)) add(IssueCode::HealthOutOfRange, "healthScore", "healthScore in [0,1]");
    if (p.bootAttempts < 0 || p.bootAttempts > 1000 || p.bootSuccesses < 0 ||
        p.bootSuccesses > p.bootAttempts)
        add(IssueCode::BootCounts, "boot", "0 <= successes <= attempts <= 1000");
    if (p.createdDay < 0 || p.createdDay > 100000 || p.updatedDay < 0 || p.updatedDay > 100000)
        add(IssueCode::DayOutOfRange, "day", "days in [0,100000]");
    else if (p.updatedDay < p.createdDay)
        add(IssueCode::UpdatedBeforeCreated, "updatedDay", "updatedDay before createdDay");
    if (p.builtin && !p.isTemplate)
        add(IssueCode::BuiltinNotTemplate, "builtin", "builtin implies template");
    const bool slotted = p.state == State::Active || p.state == State::Previous ||
                         p.state == State::Staged;
    if (p.state == State::Active && p.slot == Slot::None)
        add(IssueCode::ActiveWithoutSlot, "slot", "active package needs a slot");
    else if (slotted != (p.slot != Slot::None))
        add(IssueCode::SlotStateMismatch, "slot", "slot and state disagree");
    return issues;
}
bool validPackage(const Package& p) { return validatePackage(p).empty(); }

std::vector<std::pair<std::string, std::vector<Issue>>>
validateSet(const std::vector<Package>& packages) {
    std::vector<std::pair<std::string, std::vector<Issue>>> out;
    std::set<std::string> ids;
    std::set<int> slots;
    for (const Package& p : packages) {
        std::vector<Issue> issues = validatePackage(p);
        if (!ids.insert(p.id).second)
            issues.push_back({IssueCode::DuplicateId, "id", "duplicate id in set"});
        if (p.slot != Slot::None && !slots.insert(static_cast<int>(p.slot)).second)
            issues.push_back({IssueCode::DuplicateSlot, "slot", "two packages share a slot"});
        if (!issues.empty()) out.emplace_back(p.id, std::move(issues));
    }
    return out;
}
std::vector<Issue> validatePolicy(const Policy& policy) {
    std::vector<Issue> issues;
    if (policy.maxBootAttempts < 1 || policy.maxBootAttempts > 5)
        issues.push_back({IssueCode::BootCounts, "maxBootAttempts", "maxBootAttempts in [1,5]"});
    if (policy.confirmWindowBoots < 1 || policy.confirmWindowBoots > 10)
        issues.push_back({IssueCode::BootCounts, "confirmWindowBoots", "confirmWindowBoots in [1,10]"});
    if (!inUnit(policy.minHealthScore))
        issues.push_back({IssueCode::HealthOutOfRange, "minHealthScore", "minHealthScore in [0,1]"});
    return issues;
}

std::vector<PolicyPreset> policyPresets() {
    Policy conservative; conservative.maxBootAttempts = 2; conservative.confirmWindowBoots = 3;
    conservative.minHealthScore = 0.8;
    Policy balanced;
    Policy fast; fast.maxBootAttempts = 5; fast.confirmWindowBoots = 1;
    fast.allowDowngrade = true; fast.minHealthScore = 0.3;
    Policy recovery; recovery.maxBootAttempts = 1; recovery.confirmWindowBoots = 1;
    recovery.allowDowngrade = true; recovery.requireSignature = false;
    recovery.minHealthScore = 0.0;
    return {
        {"conservative", "Conservative", "Signed, healthy, quick rollback", conservative},
        {"balanced", "Balanced", "Default A/B update policy", balanced},
        {"fast", "Fast track", "Beta friendly, downgrade allowed", fast},
        {"recovery", "Recovery", "Last-resort restore, signature optional", recovery},
    };
}
std::vector<Package> builtinTemplates() {
    return {
        makeTemplate("tpl-stable-pi", "Stable Pi Release", "1.0.0", Channel::Stable,
                     {"pi", "stable"}, 512, "0123456789abcdef", 0.95),
        makeTemplate("tpl-beta-pi", "Beta Pi Release", "1.1.0", Channel::Beta,
                     {"pi", "beta"}, 528, "123456789abcdef0", 0.8),
        makeTemplate("tpl-recovery-pi", "Recovery Image", "0.9.0", Channel::Recovery,
                     {"pi", "recovery"}, 384, "23456789abcdef01", 0.9),
        makeTemplate("tpl-hotfix-pi", "Hotfix Bundle", "1.0.1", Channel::Stable,
                     {"pi", "hotfix"}, 96, "3456789abcdef012", 0.92),
        makeTemplate("tpl-show-pi", "Show Build", "2.0.0", Channel::Stable,
                     {"pi", "show"}, 640, "456789abcdef0123", 0.88),
        makeTemplate("tpl-minimal-pi", "Minimal Build", "1.0.0", Channel::Stable,
                     {"pi", "minimal"}, 256, "56789abcdef01234", 0.85),
    };
}

// ---- Registry core ----
Registry::Snapshot Registry::snapshot() const {
    return {packages_, policy_, activeSlot_, previousSlot_, consecutiveFailures_, activeConfirmed_};
}
void Registry::restore(const Snapshot& snap) {
    packages_ = snap.packages; policy_ = snap.policy;
    activeSlot_ = snap.activeSlot; previousSlot_ = snap.previousSlot;
    consecutiveFailures_ = snap.consecutiveFailures; activeConfirmed_ = snap.activeConfirmed;
}
void Registry::pushHistory() {
    undo_.push_back(snapshot());
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}
bool Registry::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshot());
    restore(undo_.back()); undo_.pop_back();
    return true;
}
bool Registry::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshot());
    restore(redo_.back()); redo_.pop_back();
    return true;
}
std::optional<std::size_t> Registry::indexOf(std::string_view id) const {
    for (std::size_t i = 0; i < packages_.size(); ++i)
        if (packages_[i].id == id) return i;
    return std::nullopt;
}
const Package* Registry::find(std::string_view id) const {
    const auto i = indexOf(id);
    return i ? &packages_[*i] : nullptr;
}
Package* Registry::findMut(std::string_view id) {
    const auto i = indexOf(id);
    return i ? &packages_[*i] : nullptr;
}
std::vector<std::string> Registry::ids() const {
    std::vector<std::string> out;
    for (const Package& p : packages_) out.push_back(p.id);
    return out;
}
bool Registry::add(Package package) {
    package.healthScore = quantize(package.healthScore);
    if (!validPackage(package) || find(package.id)) return false;
    if (package.slot != Slot::None && slotPackage(package.slot)) return false;
    // Slot occupants enter only through installInitial/stage, never raw add.
    if (package.slot != Slot::None) return false;
    pushHistory();
    packages_.push_back(std::move(package));
    return true;
}
bool Registry::remove(std::string_view id) {
    const auto i = indexOf(id);
    if (!i || packages_[*i].locked || packages_[*i].slot != Slot::None) return false;
    pushHistory();
    packages_.erase(packages_.begin() + static_cast<std::ptrdiff_t>(*i));
    return true;
}
bool Registry::commitEdit(std::size_t index, Package copy) {
    copy.healthScore = quantize(copy.healthScore);
    if (packages_[index].locked || !validPackage(copy)) return false;
    if (copy.slot != packages_[index].slot || copy.state != packages_[index].state) return false;
    pushHistory();
    packages_[index] = std::move(copy);
    return true;
}
bool Registry::rename(std::string_view id, std::string name) {
    const auto i = indexOf(id); if (!i) return false;
    Package copy = packages_[*i]; copy.name = std::move(name);
    return commitEdit(*i, std::move(copy));
}
bool Registry::duplicate(std::string_view id, std::string newId) {
    const Package* src = find(id);
    if (!src || find(newId)) return false;
    Package copy = *src;
    copy.id = std::move(newId);
    copy.slot = Slot::None; copy.state = State::Available;
    copy.builtin = false; copy.isTemplate = false; copy.locked = false;
    copy.bootAttempts = 0; copy.bootSuccesses = 0;
    if (!validPackage(copy)) return false;
    pushHistory();
    packages_.push_back(std::move(copy));
    return true;
}
bool Registry::setFavorite(std::string_view id, bool value) {
    const auto i = indexOf(id); if (!i) return false;
    Package copy = packages_[*i]; copy.favorite = value;
    return commitEdit(*i, std::move(copy));
}
bool Registry::setLocked(std::string_view id, bool value) {
    Package* p = findMut(id);
    if (!p || p->locked == value) return false;
    pushHistory();
    p->locked = value;
    return true;
}
bool Registry::setDescription(std::string_view id, std::string description) {
    const auto i = indexOf(id); if (!i) return false;
    Package copy = packages_[*i]; copy.description = std::move(description);
    return commitEdit(*i, std::move(copy));
}
bool Registry::setTags(std::string_view id, std::vector<std::string> tags) {
    const auto i = indexOf(id); if (!i) return false;
    Package copy = packages_[*i]; copy.tags = std::move(tags);
    return commitEdit(*i, std::move(copy));
}
bool Registry::addTag(std::string_view id, std::string tag) {
    const auto i = indexOf(id); if (!i) return false;
    Package copy = packages_[*i]; copy.tags.push_back(std::move(tag));
    return commitEdit(*i, std::move(copy));
}
bool Registry::removeTag(std::string_view id, std::string_view tag) {
    const auto i = indexOf(id); if (!i) return false;
    Package copy = packages_[*i];
    const auto it = std::find(copy.tags.begin(), copy.tags.end(), std::string(tag));
    if (it == copy.tags.end()) return false;
    copy.tags.erase(it);
    return commitEdit(*i, std::move(copy));
}
bool Registry::setHealthScore(std::string_view id, double value) {
    const auto i = indexOf(id); if (!i) return false;
    Package copy = packages_[*i]; copy.healthScore = value;
    return commitEdit(*i, std::move(copy));
}
bool Registry::setSignatureVerified(std::string_view id, bool value) {
    const auto i = indexOf(id); if (!i) return false;
    Package copy = packages_[*i]; copy.signatureVerified = value;
    return commitEdit(*i, std::move(copy));
}
bool Registry::move(std::string_view id, std::size_t newIndex) {
    const auto i = indexOf(id);
    if (!i || newIndex >= packages_.size()) return false;
    pushHistory();
    Package item = packages_[*i];
    packages_.erase(packages_.begin() + static_cast<std::ptrdiff_t>(*i));
    packages_.insert(packages_.begin() + static_cast<std::ptrdiff_t>(newIndex), std::move(item));
    return true;
}

// ---- Slots, policy, staging, rollback, boot marking ----
const Package* Registry::slotPackage(Slot slot) const {
    if (slot == Slot::None) return nullptr;
    for (const Package& p : packages_) if (p.slot == slot) return &p;
    return nullptr;
}
const Package* Registry::activePackage() const { return slotPackage(activeSlot_); }
const Package* Registry::previousPackage() const { return slotPackage(previousSlot_); }

bool Registry::installInitial(std::string_view id, Slot slot, int day) {
    Package* p = findMut(id);
    if (!p || p->locked || p->isTemplate || slot == Slot::None) return false;
    if (activeSlot_ != Slot::None || slotPackage(slot)) return false;
    if (p->slot != Slot::None || p->state != State::Available) return false;
    if (day < p->createdDay || day > 100000) return false;
    pushHistory();
    p->slot = slot; p->state = State::Active; p->updatedDay = day;
    activeSlot_ = slot; consecutiveFailures_ = 0; activeConfirmed_ = true;
    return true;
}
bool Registry::setPolicy(Policy policy) {
    policy.minHealthScore = quantize(policy.minHealthScore);
    if (!validatePolicy(policy).empty()) return false;
    pushHistory();
    policy_ = policy;
    return true;
}
bool Registry::applyPolicyPreset(std::string_view presetId) {
    for (const PolicyPreset& preset : policyPresets())
        if (preset.id == presetId) return setPolicy(preset.policy);
    return false;
}

Check Registry::checkStage(std::string_view id, int freeMiB) const {
    Check check;
    check.packageId = std::string(id);
    check.targetSlot = otherSlot(activeSlot_);
    const Package* p = find(id);
    if (!p) { check.reasons.push_back("package not found"); return check; }
    if (activeSlot_ == Slot::None) check.reasons.push_back("no active slot to update from");
    if (p->isTemplate) check.reasons.push_back("template must be instantiated first");
    if (p->locked) check.reasons.push_back("package is locked");
    if (p->state != State::Available)
        check.reasons.push_back("package is not available (state=" + stateName(p->state) + ")");
    if (policy_.requireSignature && !p->signatureVerified)
        check.reasons.push_back("signature not verified");
    if (policy_.requireChecksum && !validChecksum(p->checksum))
        check.reasons.push_back("checksum malformed");
    if (p->healthScore < policy_.minHealthScore)
        check.reasons.push_back("health score below policy floor");
    if (freeMiB < p->sizeMiB + p->minFreeMiB)
        check.reasons.push_back("not enough free space to stage");
    const Package* active = activePackage();
    if (active && !policy_.allowDowngrade && p->channel != Channel::Recovery) {
        const auto cmp = compareVersions(p->version, active->version);
        if (cmp && *cmp < 0) check.reasons.push_back("downgrade blocked by policy");
    }
    check.eligible = check.reasons.empty();
    return check;
}
Check Registry::checkRollback() const {
    Check check;
    check.targetSlot = previousSlot_;
    const Package* prev = previousPackage();
    if (!prev) { check.reasons.push_back("no previous slot package to roll back to"); return check; }
    check.packageId = prev->id;
    if (prev->state != State::Previous)
        check.reasons.push_back("previous package is not in previous state");
    if (policy_.requireSignature && !prev->signatureVerified)
        check.reasons.push_back("previous signature not verified");
    if (prev->healthScore < policy_.minHealthScore)
        check.reasons.push_back("previous health score below policy floor");
    check.eligible = check.reasons.empty();
    return check;
}
bool Registry::stage(std::string_view id, int freeMiB, int day) {
    if (!checkStage(id, freeMiB).eligible) return false;
    Package* p = findMut(id);
    if (!p || day < p->createdDay || day > 100000) return false;
    pushHistory();
    // Staging writes the inactive slot: any previous occupant is evicted
    // back to the available pool (rollback target becomes the current
    // active once the staged package activates).
    for (Package& other : packages_) {
        if (other.slot == otherSlot(activeSlot_)) {
            other.slot = Slot::None; other.state = State::Available;
        }
    }
    previousSlot_ = Slot::None;
    p = findMut(id);
    p->slot = otherSlot(activeSlot_); p->state = State::Staged; p->updatedDay = day;
    return true;
}
bool Registry::activateStaged(int day) {
    Package* staged = nullptr;
    for (Package& p : packages_) if (p.state == State::Staged) staged = &p;
    Package* active = activeSlot_ == Slot::None ? nullptr
        : const_cast<Package*>(activePackage());
    if (!staged || !active || day < staged->createdDay || day > 100000) return false;
    pushHistory();
    active->state = State::Previous;
    previousSlot_ = active->slot;
    staged->state = State::Active;
    staged->bootAttempts = 0; staged->bootSuccesses = 0; staged->updatedDay = day;
    activeSlot_ = staged->slot;
    consecutiveFailures_ = 0; activeConfirmed_ = false;
    return true;
}
bool Registry::rollback(int day) {
    if (!checkRollback().eligible) return false;
    Package* prev = const_cast<Package*>(previousPackage());
    Package* active = activeSlot_ == Slot::None ? nullptr
        : const_cast<Package*>(activePackage());
    if (!prev || day < prev->createdDay || day > 100000) return false;
    pushHistory();
    if (active) {
        active->state = consecutiveFailures_ >= policy_.maxBootAttempts
            ? State::Quarantined : State::Failed;
        active->slot = Slot::None; active->updatedDay = day;
    }
    prev->state = State::Active; prev->updatedDay = day;
    activeSlot_ = prev->slot; previousSlot_ = Slot::None;
    consecutiveFailures_ = 0; activeConfirmed_ = true;
    return true;
}

BootOutcome Registry::markBootAttempt(int day) {
    BootOutcome out;
    Package* active = activeSlot_ == Slot::None ? nullptr
        : const_cast<Package*>(activePackage());
    if (!active || day < active->createdDay || day > 100000 ||
        active->bootAttempts >= 1000) return out;
    pushHistory();
    active->bootAttempts += 1; active->updatedDay = day;
    out.recorded = true; out.confirmed = activeConfirmed_;
    out.consecutiveFailures = consecutiveFailures_; out.activeId = active->id;
    out.rollbackAdvised = policy_.autoRollback &&
                          consecutiveFailures_ >= policy_.maxBootAttempts;
    return out;
}
BootOutcome Registry::markBootSuccess(int day) {
    BootOutcome out;
    Package* active = activeSlot_ == Slot::None ? nullptr
        : const_cast<Package*>(activePackage());
    if (!active || day < active->createdDay || day > 100000 ||
        active->bootSuccesses >= active->bootAttempts) return out;
    pushHistory();
    active->bootSuccesses += 1; active->updatedDay = day;
    consecutiveFailures_ = 0;
    if (active->bootSuccesses >= policy_.confirmWindowBoots) activeConfirmed_ = true;
    out.recorded = true; out.confirmed = activeConfirmed_;
    out.consecutiveFailures = 0; out.activeId = active->id;
    return out;
}
BootOutcome Registry::markBootFailure(int day) {
    BootOutcome out;
    Package* active = activeSlot_ == Slot::None ? nullptr
        : const_cast<Package*>(activePackage());
    if (!active || day < active->createdDay || day > 100000) return out;
    pushHistory();
    active->updatedDay = day;
    consecutiveFailures_ += 1;
    out.recorded = true; out.confirmed = activeConfirmed_;
    out.consecutiveFailures = consecutiveFailures_; out.activeId = active->id;
    out.rollbackAdvised = policy_.autoRollback &&
                          consecutiveFailures_ >= policy_.maxBootAttempts;
    return out;
}

// ---- Templates ----
int Registry::loadTemplates() {
    int added = 0;
    std::vector<Package> fresh;
    for (Package& tpl : builtinTemplates())
        if (!find(tpl.id)) { fresh.push_back(std::move(tpl)); ++added; }
    if (added == 0) return 0;
    pushHistory();
    for (Package& tpl : fresh) packages_.push_back(std::move(tpl));
    return added;
}
bool Registry::instantiateTemplate(std::string_view templateId, std::string newId,
                                   std::string name, std::string version, int day) {
    const Package* tpl = find(templateId);
    if (!tpl || !tpl->isTemplate || find(newId)) return false;
    if (day < 0 || day > 100000) return false;
    Package copy = *tpl;
    copy.id = std::move(newId); copy.name = std::move(name);
    copy.version = std::move(version);
    copy.slot = Slot::None; copy.state = State::Available;
    copy.builtin = false; copy.isTemplate = false; copy.locked = false;
    copy.favorite = false; copy.bootAttempts = 0; copy.bootSuccesses = 0;
    copy.createdDay = day; copy.updatedDay = day;
    if (!validPackage(copy)) return false;
    pushHistory();
    packages_.push_back(std::move(copy));
    return true;
}

// ---- Search / stats / batch / report ----
std::vector<std::string> Registry::search(const Filter& filter) const {
    const std::string query = lower(filter.query);
    const std::string tag = lower(filter.tag);
    std::vector<const Package*> hits;
    for (const Package& p : packages_) {
        if (filter.channel && p.channel != *filter.channel) continue;
        if (filter.state && p.state != *filter.state) continue;
        if (filter.slot && p.slot != *filter.slot) continue;
        if (filter.source && p.source != *filter.source) continue;
        if (filter.favoritesOnly && !p.favorite) continue;
        if (filter.templatesOnly && !p.isTemplate) continue;
        if (filter.signedOnly && !p.signatureVerified) continue;
        if (p.healthScore < filter.minHealth) continue;
        if (!tag.empty()) {
            bool found = false;
            for (const std::string& t : p.tags) if (lower(t) == tag) found = true;
            if (!found) continue;
        }
        if (!query.empty()) {
            std::string hay = lower(p.id + " " + p.name + " " + p.version + " " +
                                    p.description + " " + channelName(p.channel) + " " +
                                    stateName(p.state) + " " + sourceName(p.source) +
                                    " slot " + slotName(p.slot));
            for (const std::string& t : p.tags) hay += " " + lower(t);
            if (hay.find(query) == std::string::npos) continue;
        }
        hits.push_back(&p);
    }
    if (filter.sort != SortKey::Registry) {
        std::stable_sort(hits.begin(), hits.end(), [&](const Package* a, const Package* b) {
            int cmp = 0;
            switch (filter.sort) {
                case SortKey::Name: cmp = lower(a->name).compare(lower(b->name)); break;
                case SortKey::Version: cmp = compareVersions(a->version, b->version).value_or(0); break;
                case SortKey::Size: cmp = (a->sizeMiB > b->sizeMiB) - (a->sizeMiB < b->sizeMiB); break;
                case SortKey::Health:
                    cmp = (a->healthScore > b->healthScore) - (a->healthScore < b->healthScore); break;
                case SortKey::Updated: cmp = (a->updatedDay > b->updatedDay) - (a->updatedDay < b->updatedDay); break;
                case SortKey::Channel:
                    cmp = channelName(a->channel).compare(channelName(b->channel)); break;
                case SortKey::Registry: break;
            }
            if (cmp == 0) cmp = a->id.compare(b->id);
            return filter.ascending ? cmp < 0 : cmp > 0;
        });
    } else if (!filter.ascending) {
        std::reverse(hits.begin(), hits.end());
    }
    std::vector<std::string> out;
    for (const Package* p : hits) out.push_back(p->id);
    return out;
}
static std::vector<std::pair<std::string, int>> countBy(
        const std::vector<Package>& packages, int which) {
    std::map<std::string, int> counts;
    for (const Package& p : packages) {
        if (which == 0) { for (const std::string& t : p.tags) counts[t] += 1; }
        else if (which == 1) counts[channelName(p.channel)] += 1;
        else counts[stateName(p.state)] += 1;
    }
    return {counts.begin(), counts.end()};
}
std::vector<std::pair<std::string, int>> Registry::tags() const { return countBy(packages_, 0); }
std::vector<std::pair<std::string, int>> Registry::channels() const { return countBy(packages_, 1); }
std::vector<std::pair<std::string, int>> Registry::states() const { return countBy(packages_, 2); }

Stats Registry::stats() const {
    Stats s;
    s.total = packages_.size();
    double healthSum = 0.0;
    const Package* newest = nullptr;
    for (const Package& p : packages_) {
        if (p.isTemplate) ++s.templates;
        if (p.favorite) ++s.favorites;
        if (p.signatureVerified) ++s.signedCount;
        if (p.state == State::Staged) ++s.staged;
        if (p.state == State::Failed) ++s.failed;
        if (p.state == State::Quarantined) ++s.quarantined;
        healthSum += p.healthScore;
        if (!newest || compareVersions(p.version, newest->version).value_or(0) > 0 ||
            (p.version == newest->version && p.id < newest->id)) newest = &p;
    }
    if (s.total) s.averageHealth = quantize(healthSum / static_cast<double>(s.total));
    if (const Package* a = activePackage()) s.activeId = a->id;
    if (const Package* p = previousPackage()) s.previousId = p->id;
    if (newest) s.newestId = newest->id;
    return s;
}
std::vector<std::pair<std::string, std::vector<Issue>>> Registry::validateAll() const {
    return validateSet(packages_);
}

BatchResult Registry::batchSetFavorite(const std::vector<std::string>& ids, bool value) {
    BatchResult result;
    std::vector<Package*> targets;
    for (const std::string& id : ids) {
        Package* p = findMut(id);
        if (!p) ++result.missing;
        else if (p->locked) ++result.skippedLocked;
        else if (p->favorite != value) targets.push_back(p);
    }
    if (!targets.empty()) {
        pushHistory();
        for (Package* p : targets) { p->favorite = value; ++result.changed; }
    }
    return result;
}
BatchResult Registry::batchAddTag(const std::vector<std::string>& ids, std::string tag) {
    BatchResult result;
    if (!validSlug(tag)) { result.missing = static_cast<int>(ids.size()); return result; }
    std::vector<Package*> targets;
    for (const std::string& id : ids) {
        Package* p = findMut(id);
        if (!p) ++result.missing;
        else if (p->locked) ++result.skippedLocked;
        else if (std::find(p->tags.begin(), p->tags.end(), tag) == p->tags.end() &&
                 p->tags.size() < 16) targets.push_back(p);
    }
    if (!targets.empty()) {
        pushHistory();
        for (Package* p : targets) { p->tags.push_back(tag); ++result.changed; }
    }
    return result;
}
BatchResult Registry::batchRemoveTag(const std::vector<std::string>& ids, std::string_view tag) {
    BatchResult result;
    std::vector<Package*> targets;
    for (const std::string& id : ids) {
        Package* p = findMut(id);
        if (!p) ++result.missing;
        else if (p->locked) ++result.skippedLocked;
        else if (std::find(p->tags.begin(), p->tags.end(), std::string(tag)) != p->tags.end())
            targets.push_back(p);
    }
    if (!targets.empty()) {
        pushHistory();
        for (Package* p : targets) {
            p->tags.erase(std::find(p->tags.begin(), p->tags.end(), std::string(tag)));
            ++result.changed;
        }
    }
    return result;
}
BatchResult Registry::batchPrefixName(const std::vector<std::string>& ids, std::string_view prefix) {
    BatchResult result;
    std::vector<Package*> targets;
    for (const std::string& id : ids) {
        Package* p = findMut(id);
        if (!p) ++result.missing;
        else if (p->locked) ++result.skippedLocked;
        else if (prefix.size() + p->name.size() <= 80 && !hasControl(prefix) &&
                 p->name.rfind(std::string(prefix), 0) != 0) targets.push_back(p);
    }
    if (!targets.empty()) {
        pushHistory();
        for (Package* p : targets) { p->name = std::string(prefix) + p->name; ++result.changed; }
    }
    return result;
}
BatchResult Registry::batchDelete(const std::vector<std::string>& ids) {
    BatchResult result;
    std::set<std::string> doomed;
    for (const std::string& id : ids) {
        const Package* p = find(id);
        if (!p) ++result.missing;
        else if (p->locked || p->slot != Slot::None) ++result.skippedLocked;
        else if (doomed.insert(id).second) ++result.changed;
    }
    if (!doomed.empty()) {
        pushHistory();
        std::erase_if(packages_, [&](const Package& p) { return doomed.count(p.id) > 0; });
    }
    return result;
}

std::string Registry::report(ReportFormat format, const Filter& filter) const {
    const std::vector<std::string> order = search(filter);
    std::string out;
    if (format == ReportFormat::Csv) {
        out = "id,name,version,channel,slot,state,source,sizeMiB,health,signed\n";
        for (const std::string& id : order) {
            const Package* p = find(id);
            out += csvField(p->id) + "," + csvField(p->name) + "," + p->version + "," +
                   channelName(p->channel) + "," + slotName(p->slot) + "," +
                   stateName(p->state) + "," + sourceName(p->source) + "," +
                   std::to_string(p->sizeMiB) + "," +
                   std::to_string(static_cast<long long>(std::round(p->healthScore * 1000))) +
                   "," + (p->signatureVerified ? "1" : "0") + "\n";
        }
        return out;
    }
    if (format == ReportFormat::Markdown) {
        out = "| id | name | version | slot | state |\n|---|---|---|---|---|\n";
        for (const std::string& id : order) {
            const Package* p = find(id);
            out += "| " + p->id + " | " + p->name + " | " + p->version + " | " +
                   slotName(p->slot) + " | " + stateName(p->state) + " |\n";
        }
        return out;
    }
    out = "Update/rollback registry (demo model)\n";
    out += "active slot " + slotName(activeSlot_) + ", previous slot " +
           slotName(previousSlot_) + ", consecutive failures " +
           std::to_string(consecutiveFailures_) + "\n";
    for (const std::string& id : order) {
        const Package* p = find(id);
        out += p->id + " " + p->name + " v" + p->version + " [" + channelName(p->channel) +
               "] slot " + slotName(p->slot) + " " + stateName(p->state) + "\n";
    }
    return out;
}

// ---- Codec / import / export ----
std::string Registry::encodeParsed(const Parsed& parsed) {
    std::string body = "LUMEN-UPDROLL/1\n";
    const Policy& pol = parsed.policy;
    body += "policy|" + std::to_string(pol.maxBootAttempts) + "|" +
            std::to_string(pol.confirmWindowBoots) + "|" +
            (pol.requireSignature ? "1" : "0") + "|" + (pol.requireChecksum ? "1" : "0") +
            "|" + (pol.allowDowngrade ? "1" : "0") + "|" + (pol.autoRollback ? "1" : "0") +
            "|" + std::to_string(static_cast<long long>(std::round(pol.minHealthScore * 1000))) + "\n";
    body += "slots|" + slotName(parsed.activeSlot) + "|" + slotName(parsed.previousSlot) +
            "|" + std::to_string(parsed.consecutiveFailures) + "|" +
            (parsed.activeConfirmed ? "1" : "0") + "\n";
    body += "count|" + std::to_string(parsed.packages.size()) + "\n";
    for (const Package& p : parsed.packages) {
        std::string tags;
        for (std::size_t i = 0; i < p.tags.size(); ++i) {
            if (i) tags += ",";
            tags += escapeField(p.tags[i]);
        }
        body += "pkg|" + escapeField(p.id) + "|" + escapeField(p.name) + "|" + p.version +
                "|" + escapeField(p.description) + "|" + channelName(p.channel) + "|" +
                slotName(p.slot) + "|" + stateName(p.state) + "|" + sourceName(p.source) +
                "|" + tags + "|" + std::to_string(p.sizeMiB) + "|" +
                std::to_string(p.minFreeMiB) + "|" + p.checksum + "|" +
                (p.signatureVerified ? "1" : "0") + "|" +
                std::to_string(static_cast<long long>(std::round(p.healthScore * 1000))) +
                "|" + std::to_string(p.bootAttempts) + "|" +
                std::to_string(p.bootSuccesses) + "|" + std::to_string(p.createdDay) +
                "|" + std::to_string(p.updatedDay) + "|" + (p.favorite ? "1" : "0") +
                "|" + (p.locked ? "1" : "0") + "|" + (p.isTemplate ? "1" : "0") +
                "|" + (p.builtin ? "1" : "0") + "\n";
    }
    return body + "checksum|" + fnvHex(body) + "\n";
}
std::optional<Registry::Parsed> Registry::parseProfile(std::string_view text) {
    const std::size_t marker = text.rfind("checksum|");
    if (marker == std::string_view::npos) return std::nullopt;
    const std::string_view body = text.substr(0, marker);
    std::string tail(text.substr(marker + 9));
    if (!tail.empty() && tail.back() == '\n') tail.pop_back();
    if (tail != fnvHex(body)) return std::nullopt;
    std::vector<std::string> lines = split(body, '\n');
    if (!lines.empty() && lines.back().empty()) lines.pop_back();
    if (lines.size() < 4 || lines[0] != "LUMEN-UPDROLL/1") return std::nullopt;
    Parsed parsed;
    auto boolField = [](const std::string& s) -> std::optional<bool> {
        if (s == "0") return false;
        if (s == "1") return true;
        return std::nullopt;
    };
    {
        const auto f = split(lines[1], '|');
        if (f.size() != 8 || f[0] != "policy") return std::nullopt;
        const auto maxBoot = parseInt(f[1]), confirm = parseInt(f[2]), health = parseInt(f[7]);
        const auto sig = boolField(f[3]), chk = boolField(f[4]);
        const auto down = boolField(f[5]), autoRb = boolField(f[6]);
        if (!maxBoot || !confirm || !health || !sig || !chk || !down || !autoRb)
            return std::nullopt;
        parsed.policy.maxBootAttempts = static_cast<int>(*maxBoot);
        parsed.policy.confirmWindowBoots = static_cast<int>(*confirm);
        parsed.policy.requireSignature = *sig;
        parsed.policy.requireChecksum = *chk;
        parsed.policy.allowDowngrade = *down;
        parsed.policy.autoRollback = *autoRb;
        parsed.policy.minHealthScore = static_cast<double>(*health) / 1000.0;
        if (!validatePolicy(parsed.policy).empty()) return std::nullopt;
    }
    {
        const auto f = split(lines[2], '|');
        if (f.size() != 5 || f[0] != "slots") return std::nullopt;
        const auto active = parseSlot(f[1]), previous = parseSlot(f[2]);
        const auto failures = parseInt(f[3]);
        const auto confirmed = boolField(f[4]);
        if (!active || !previous || !failures || !confirmed) return std::nullopt;
        if (*failures < 0 || *failures > 1000) return std::nullopt;
        if (*active != Slot::None && *active == *previous) return std::nullopt;
        parsed.activeSlot = *active; parsed.previousSlot = *previous;
        parsed.consecutiveFailures = static_cast<int>(*failures);
        parsed.activeConfirmed = *confirmed;
    }
    const auto countFields = split(lines[3], '|');
    if (countFields.size() != 2 || countFields[0] != "count") return std::nullopt;
    const auto count = parseInt(countFields[1]);
    if (!count || *count < 0 || lines.size() != 4 + static_cast<std::size_t>(*count))
        return std::nullopt;
    for (std::size_t li = 4; li < lines.size(); ++li) {
        const auto f = split(lines[li], '|');
        if (f.size() != 23 || f[0] != "pkg") return std::nullopt;
        Package p;
        const auto id = unescapeField(f[1]), name = unescapeField(f[2]);
        const auto desc = unescapeField(f[4]);
        const auto channel = parseChannel(f[5]);
        const auto slot = parseSlot(f[6]);
        const auto state = parseState(f[7]);
        const auto source = parseSource(f[8]);
        if (!id || !name || !desc || !channel || !slot || !state || !source)
            return std::nullopt;
        p.id = *id; p.name = *name; p.version = f[3]; p.description = *desc;
        p.channel = *channel; p.slot = *slot; p.state = *state; p.source = *source;
        if (!f[9].empty()) {
            for (const std::string& rawTag : split(f[9], ',')) {
                const auto tag = unescapeField(rawTag);
                if (!tag) return std::nullopt;
                p.tags.push_back(*tag);
            }
        }
        const auto size = parseInt(f[10]), minFree = parseInt(f[11]);
        const auto sig = boolField(f[13]);
        const auto health = parseInt(f[14]);
        const auto attempts = parseInt(f[15]), successes = parseInt(f[16]);
        const auto created = parseInt(f[17]), updated = parseInt(f[18]);
        const auto fav = boolField(f[19]), locked = boolField(f[20]);
        const auto tpl = boolField(f[21]), builtin = boolField(f[22]);
        if (!size || !minFree || !sig || !health || !attempts || !successes ||
            !created || !updated || !fav || !locked || !tpl || !builtin)
            return std::nullopt;
        p.sizeMiB = static_cast<int>(*size); p.minFreeMiB = static_cast<int>(*minFree);
        p.checksum = f[12]; p.signatureVerified = *sig;
        p.healthScore = static_cast<double>(*health) / 1000.0;
        p.bootAttempts = static_cast<int>(*attempts);
        p.bootSuccesses = static_cast<int>(*successes);
        p.createdDay = static_cast<int>(*created);
        p.updatedDay = static_cast<int>(*updated);
        p.favorite = *fav; p.locked = *locked; p.isTemplate = *tpl; p.builtin = *builtin;
        parsed.packages.push_back(std::move(p));
    }
    if (!validateSet(parsed.packages).empty()) return std::nullopt;
    // Slot pointers must agree with occupants and their states.
    auto occupant = [&](Slot slot) -> const Package* {
        for (const Package& p : parsed.packages) if (p.slot == slot && slot != Slot::None) return &p;
        return nullptr;
    };
    if (parsed.activeSlot != Slot::None) {
        const Package* a = occupant(parsed.activeSlot);
        if (!a || a->state != State::Active) return std::nullopt;
    }
    if (parsed.previousSlot != Slot::None) {
        const Package* prev = occupant(parsed.previousSlot);
        if (!prev || prev->state != State::Previous) return std::nullopt;
    }
    for (const Package& p : parsed.packages) {
        if (p.state == State::Active && p.slot != parsed.activeSlot) return std::nullopt;
        if (p.state == State::Previous && p.slot != parsed.previousSlot) return std::nullopt;
        if (p.state == State::Staged && p.slot == parsed.activeSlot) return std::nullopt;
    }
    return parsed;
}
std::string Registry::encode() const {
    Parsed parsed;
    parsed.packages = packages_; parsed.policy = policy_;
    parsed.activeSlot = activeSlot_; parsed.previousSlot = previousSlot_;
    parsed.consecutiveFailures = consecutiveFailures_;
    parsed.activeConfirmed = activeConfirmed_;
    return encodeParsed(parsed);
}
bool Registry::decode(std::string_view text) {
    const auto parsed = parseProfile(text);
    if (!parsed) return false;
    packages_ = parsed->packages; policy_ = parsed->policy;
    activeSlot_ = parsed->activeSlot; previousSlot_ = parsed->previousSlot;
    consecutiveFailures_ = parsed->consecutiveFailures;
    activeConfirmed_ = parsed->activeConfirmed;
    undo_.clear(); redo_.clear(); teach_ = TeachStats{};
    return true;
}
std::string Registry::exportText(const std::vector<std::string>& ids) const {
    // Package exchange profile: slot occupancy never travels; imported
    // packages land as available (or keep failed/quarantined history).
    Parsed parsed;
    parsed.policy = policy_;
    for (const Package& p : packages_) {
        if (!ids.empty() &&
            std::find(ids.begin(), ids.end(), p.id) == ids.end()) continue;
        Package copy = p;
        copy.slot = Slot::None;
        if (copy.state == State::Active || copy.state == State::Previous ||
            copy.state == State::Staged) copy.state = State::Available;
        parsed.packages.push_back(std::move(copy));
    }
    return encodeParsed(parsed);
}
ImportResult Registry::importText(std::string_view text, MergePolicy policy) {
    ImportResult result;
    const auto parsed = parseProfile(text);
    if (!parsed) { result.invalid = 1; return result; }
    pushHistory();
    for (Package incoming : parsed->packages) {
        // Import never installs into a slot.
        incoming.slot = Slot::None;
        if (incoming.state == State::Active || incoming.state == State::Previous ||
            incoming.state == State::Staged) incoming.state = State::Available;
        Package* existing = findMut(incoming.id);
        if (!existing) {
            packages_.push_back(std::move(incoming));
            ++result.added;
        } else if (policy == MergePolicy::SkipExisting) {
            ++result.skipped;
        } else if (policy == MergePolicy::ReplaceExisting) {
            if (existing->locked || existing->slot != Slot::None) ++result.skipped;
            else { *existing = std::move(incoming); ++result.replaced; }
        } else {
            std::string base = incoming.id;
            int suffix = 2;
            std::string candidate = base + "-2";
            while (find(candidate) && candidate.size() <= 64) {
                ++suffix;
                candidate = base + "-" + std::to_string(suffix);
            }
            if (candidate.size() > 64 || !validSlug(candidate)) { ++result.skipped; continue; }
            incoming.id = candidate;
            incoming.builtin = false;
            packages_.push_back(std::move(incoming));
            ++result.renamed;
        }
    }
    if (result.added + result.replaced + result.renamed == 0) {
        // Nothing changed: drop the history entry we just pushed.
        undo_.pop_back();
    }
    return result;
}

// ---- A11y / AI hooks ----
std::vector<A11yNode> Registry::a11yNodes() const {
    std::vector<A11yNode> nodes;
    for (const Package& p : packages_) {
        nodes.push_back({p.id, p.name + " " + p.version, "listitem",
                         stateName(p.state) + ", slot " + slotName(p.slot) + ", " +
                             channelName(p.channel),
                         true, p.state == State::Active});
    }
    return nodes;
}
std::string Registry::announce(std::string_view id) const {
    const Package* p = find(id);
    if (!p) return "Package not found";
    return p->name + " version " + p->version + ", " + stateName(p->state) +
           ", slot " + slotName(p->slot) + ", " +
           (p->signatureVerified ? "signature verified" : "signature not verified");
}
Intent Registry::proposeStage(std::string_view id, int freeMiB) const {
    Intent intent;
    intent.packageId = std::string(id);
    intent.action = "stage";
    const Check check = checkStage(id, freeMiB);
    const Package* p = find(id);
    intent.valid = check.eligible;
    intent.confidence = p ? p->healthScore : 0.0;
    intent.explanation = check.eligible
        ? "Stage onto slot " + slotName(check.targetSlot) + " (model preview only)"
        : "Blocked: " + (check.reasons.empty() ? std::string("unknown") : check.reasons.front());
    return intent;
}
Intent Registry::proposeRollback() const {
    Intent intent;
    intent.action = "rollback";
    const Check check = checkRollback();
    intent.packageId = check.packageId;
    intent.valid = check.eligible;
    const Package* prev = previousPackage();
    intent.confidence = prev ? prev->healthScore : 0.0;
    intent.explanation = check.eligible
        ? "Roll back to slot " + slotName(check.targetSlot) + " (model preview only)"
        : "Blocked: " + (check.reasons.empty() ? std::string("unknown") : check.reasons.front());
    return intent;
}
bool Registry::teach(std::string_view id, bool accepted, bool edited) {
    if (!find(id)) return false;
    if (edited) ++teach_.edited;
    else if (accepted) ++teach_.accepted;
    else ++teach_.rejected;
    return true;
}

} // namespace lumen::updroll
