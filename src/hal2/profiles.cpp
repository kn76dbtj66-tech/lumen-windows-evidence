// LUMEN hal2 adapter profiles. Data/planning only: a profile never enables
// output and never touches hardware (see profiles.hpp).
#include "lumen/hal2/profiles.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::hal2 {
namespace {

bool fail(std::string* e, const std::string& msg) {
    if (e) *e = msg;
    return false;
}

Issue err(const char* code, std::string msg, const std::string& ctx = {}) {
    return {Severity::Error, code, std::move(msg), ctx};
}
Issue warn(const char* code, std::string msg, const std::string& ctx = {}) {
    return {Severity::Warning, code, std::move(msg), ctx};
}

bool singleLine(const std::string& s) {
    return s.find_first_of("\r\n") == std::string::npos;
}

AdapterProfile make(const char* id, const char* name, hal::AdapterKind kind) {
    AdapterProfile p;
    p.id = id;
    p.name = name;
    p.kind = kind;
    p.builtIn = true;
    return p;
}

std::string boolText(bool b) { return b ? "true" : "false"; }

bool parseBool(const std::string& v, bool& out) {
    if (v == "true" || v == "1" || v == "yes") { out = true; return true; }
    if (v == "false" || v == "0" || v == "no") { out = false; return true; }
    return false;
}

bool parseInt(const std::string& v, int& out) {
    if (v.empty()) return false;
    try {
        std::size_t used = 0;
        const int n = std::stoi(v, &used);
        if (used != v.size()) return false;
        out = n;
        return true;
    } catch (...) {
        return false;
    }
}

}  // namespace

const char* mergeModeName(MergeMode m) {
    switch (m) {
        case MergeMode::Htp: return "htp";
        case MergeMode::Ltp: return "ltp";
        case MergeMode::Priority: return "priority";
        case MergeMode::Off: return "off";
    }
    return "unknown";
}
const char* failSafeModeName(FailSafeMode m) {
    switch (m) {
        case FailSafeMode::Blackout: return "blackout";
        case FailSafeMode::HoldLastLook: return "hold-last-look";
        case FailSafeMode::FadeToBlack: return "fade-to-black";
    }
    return "unknown";
}
const char* refreshModeName(RefreshMode m) {
    switch (m) {
        case RefreshMode::FixedRate: return "fixed-rate";
        case RefreshMode::OnChange: return "on-change";
        case RefreshMode::FixedPlusHeartbeat: return "fixed-plus-heartbeat";
    }
    return "unknown";
}
std::optional<MergeMode> mergeModeFromName(const std::string& name) {
    for (MergeMode m : {MergeMode::Htp, MergeMode::Ltp, MergeMode::Priority, MergeMode::Off})
        if (name == mergeModeName(m)) return m;
    return std::nullopt;
}
std::optional<FailSafeMode> failSafeModeFromName(const std::string& name) {
    for (FailSafeMode m : {FailSafeMode::Blackout, FailSafeMode::HoldLastLook,
                           FailSafeMode::FadeToBlack})
        if (name == failSafeModeName(m)) return m;
    return std::nullopt;
}
std::optional<RefreshMode> refreshModeFromName(const std::string& name) {
    for (RefreshMode m : {RefreshMode::FixedRate, RefreshMode::OnChange,
                          RefreshMode::FixedPlusHeartbeat})
        if (name == refreshModeName(m)) return m;
    return std::nullopt;
}

const char* adapterKindKey(hal::AdapterKind k) {
    switch (k) {
        case hal::AdapterKind::VirtualDemo: return "virtual-demo";
        case hal::AdapterKind::EnttecOpen: return "enttec-open";
        case hal::AdapterKind::EnttecPro: return "enttec-pro";
        case hal::AdapterKind::EnttecProMk2: return "enttec-pro-mk2";
        case hal::AdapterKind::Udmx: return "udmx";
        case hal::AdapterKind::GenericSerial: return "generic-serial";
        case hal::AdapterKind::FtdiGeneric: return "ftdi-generic";
        case hal::AdapterKind::ArtNet: return "artnet";
        case hal::AdapterKind::Sacn: return "sacn";
    }
    return "unknown";
}
std::optional<hal::AdapterKind> adapterKindFromKey(const std::string& key) {
    using K = hal::AdapterKind;
    for (K k : {K::VirtualDemo, K::EnttecOpen, K::EnttecPro, K::EnttecProMk2, K::Udmx,
                K::GenericSerial, K::FtdiGeneric, K::ArtNet, K::Sacn})
        if (key == adapterKindKey(k)) return k;
    return std::nullopt;
}

bool isSerialKind(hal::AdapterKind k) {
    using K = hal::AdapterKind;
    return k == K::EnttecOpen || k == K::EnttecPro || k == K::EnttecProMk2 ||
           k == K::Udmx || k == K::GenericSerial || k == K::FtdiGeneric;
}
bool kindCanCarryRdm(hal::AdapterKind k) {
    using K = hal::AdapterKind;
    // RDM rides DMX512 wiring (serial kinds) or Art-Net (ArtRdm). sACN has no
    // RDM channel of its own (that is RDMnet); the virtual demo has no wire.
    return isSerialKind(k) || k == K::ArtNet;
}
int maxUniversesForKind(hal::AdapterKind k) {
    using K = hal::AdapterKind;
    switch (k) {
        case K::EnttecOpen:
        case K::EnttecPro:
        case K::Udmx: return 1;
        case K::EnttecProMk2: return 2;
        case K::GenericSerial:
        case K::FtdiGeneric: return 4;
        case K::VirtualDemo:
        case K::ArtNet:
        case K::Sacn: return 256;
    }
    return 1;
}

double estimatedFrameMs(const AdapterProfile& p) {
    if (!isSerialKind(p.kind))
        return p.refreshHz > 0 ? 1000.0 / p.refreshHz : 0.0;
    // break + MAB + start code + slots, 44 us per slot at 250 kbit/s.
    const double us = p.breakUs + p.mabUs + (p.slots + 1) * 44.0;
    return us / 1000.0;
}
double maxSustainableHz(const AdapterProfile& p) {
    const double ms = estimatedFrameMs(p);
    if (!isSerialKind(p.kind)) return 60.0;  // profile refresh ceiling
    return ms > 0 ? 1000.0 / ms : 0.0;
}

std::vector<Issue> validateProfile(const AdapterProfile& p) {
    std::vector<Issue> out;
    const std::string ctx = p.id;
    if (!isValidId(p.id))
        out.push_back(err("profile-id", "profile id must be 1-64 chars of [a-z0-9-_]", ctx));
    if (trim(p.name).empty() || !singleLine(p.name))
        out.push_back(err("profile-name", "profile name must be a non-empty single line", ctx));
    if (!singleLine(p.description))
        out.push_back(err("profile-description", "description must be a single line", ctx));
    const int maxU = maxUniversesForKind(p.kind);
    if (p.universeCount < 1 || p.universeCount > maxU)
        out.push_back(err("profile-universes",
                          "universeCount must be 1.." + std::to_string(maxU) + " for " +
                              adapterKindKey(p.kind),
                          ctx));
    if (p.refreshHz < 1 || p.refreshHz > 60)
        out.push_back(err("profile-refresh", "refreshHz must be 1..60", ctx));
    if (p.slots < 1 || p.slots > 512)
        out.push_back(err("profile-slots", "slots must be 1..512", ctx));
    if (isSerialKind(p.kind)) {
        if (p.breakUs < 88 || p.breakUs > 1000)
            out.push_back(err("profile-break", "breakUs must be 88..1000 (DMX512 minimum 88)", ctx));
        if (p.mabUs < 8 || p.mabUs > 1000)
            out.push_back(err("profile-mab", "mabUs must be 8..1000 (DMX512 minimum 8)", ctx));
        if (p.refreshMode != RefreshMode::OnChange &&
            p.refreshHz > maxSustainableHz(p))
            out.push_back(warn("profile-refresh-unsustainable",
                               "refreshHz exceeds the sustainable rate for this frame "
                               "size/timing; frames will be paced by the wire",
                               ctx));
    }
    if (p.refreshMode != RefreshMode::FixedRate &&
        (p.heartbeatMs < 100 || p.heartbeatMs > 10000))
        out.push_back(err("profile-heartbeat", "heartbeatMs must be 100..10000", ctx));
    if (p.sacnPriority < 0 || p.sacnPriority > 200)
        out.push_back(err("profile-sacn-priority", "sacnPriority must be 0..200 (E1.31)", ctx));
    if (p.kind != hal::AdapterKind::Sacn && p.sacnPriority != 100)
        out.push_back(warn("profile-sacn-priority-unused",
                           "sacnPriority only applies to sACN profiles", ctx));
    if (p.rdmEnabled && !p.supportsRdm)
        out.push_back(err("profile-rdm", "rdmEnabled requires supportsRdm", ctx));
    if (p.supportsRdm && !kindCanCarryRdm(p.kind))
        out.push_back(err("profile-rdm-kind",
                          std::string(adapterKindKey(p.kind)) + " cannot carry RDM", ctx));
    if (p.failSafe == FailSafeMode::FadeToBlack &&
        (p.fadeToBlackMs < 1 || p.fadeToBlackMs > 60000))
        out.push_back(err("profile-fade", "fadeToBlackMs must be 1..60000 for fade-to-black", ctx));
    if (p.failSafe == FailSafeMode::HoldLastLook)
        out.push_back(warn("profile-hold-last-look",
                           "hold-last-look leaves fixtures lit on signal loss; "
                           "confirm the venue allows it",
                           ctx));
    for (const std::string& tag : p.tags)
        if (tag.empty() || tag.find_first_of(";\r\n") != std::string::npos)
            out.push_back(err("profile-tag", "tags must be non-empty and contain no ';'", ctx));
    return out;
}

std::vector<AdapterProfile> builtinProfiles() {
    using K = hal::AdapterKind;
    std::vector<AdapterProfile> out;

    AdapterProfile virt = make("virtual-demo", "Virtual demo (default)", K::VirtualDemo);
    virt.description = "In-memory demo output; the safe default, no hardware.";
    virt.universeCount = 16;
    virt.tags = {"demo", "default", "safe"};
    out.push_back(virt);

    AdapterProfile open = make("enttec-open", "Enttec Open DMX", K::EnttecOpen);
    open.description = "Host-timed FTDI widget; refresh paced by the wire.";
    open.refreshHz = 40;
    open.tags = {"usb", "ftdi"};
    out.push_back(open);

    AdapterProfile pro = make("enttec-pro", "Enttec DMX USB Pro", K::EnttecPro);
    pro.description = "Widget-timed output with RDM support.";
    pro.supportsRdm = true;
    pro.tags = {"usb", "rdm"};
    out.push_back(pro);

    AdapterProfile mk2 = make("enttec-pro-mk2", "Enttec DMX USB Pro Mk2 (2 ports)",
                              K::EnttecProMk2);
    mk2.description = "Two DMX ports, widget-timed, RDM capable.";
    mk2.universeCount = 2;
    mk2.supportsRdm = true;
    mk2.tags = {"usb", "rdm", "dual"};
    out.push_back(mk2);

    AdapterProfile udmx = make("udmx", "uDMX", K::Udmx);
    udmx.description = "Low-cost USB DMX; host-timed, single universe.";
    udmx.refreshHz = 30;
    udmx.tags = {"usb", "budget"};
    out.push_back(udmx);

    AdapterProfile serial = make("generic-serial", "Generic serial DMX512", K::GenericSerial);
    serial.description = "Any serial port bit-banging DMX512 timing.";
    serial.tags = {"serial"};
    out.push_back(serial);

    AdapterProfile ftdi = make("ftdi-generic", "FTDI generic DMX", K::FtdiGeneric);
    ftdi.description = "FTDI-based interface identified manually.";
    ftdi.tags = {"usb", "ftdi"};
    out.push_back(ftdi);

    AdapterProfile art = make("artnet-node", "Art-Net node", K::ArtNet);
    art.description = "Art-Net DMX over UDP; RDM via ArtRdm.";
    art.universeCount = 8;
    art.supportsRdm = true;
    art.tags = {"network", "artnet", "rdm"};
    out.push_back(art);

    AdapterProfile sacn = make("sacn-source", "sACN source (E1.31)", K::Sacn);
    sacn.description = "Streaming ACN source, priority 100.";
    sacn.universeCount = 8;
    sacn.tags = {"network", "sacn"};
    out.push_back(sacn);

    AdapterProfile theatre = make("theatre-smooth", "Theatre smooth (Art-Net)", K::ArtNet);
    theatre.description = "Gentle refresh and a 2 s fade to black on signal loss.";
    theatre.universeCount = 4;
    theatre.refreshHz = 25;
    theatre.failSafe = FailSafeMode::FadeToBlack;
    theatre.fadeToBlackMs = 2000;
    theatre.supportsRdm = true;
    theatre.tags = {"network", "theatre", "fade"};
    out.push_back(theatre);

    AdapterProfile install = make("install-low-rate", "Install low-rate (sACN)", K::Sacn);
    install.description = "On-change updates with heartbeat for fixed installs.";
    install.universeCount = 4;
    install.refreshMode = RefreshMode::OnChange;
    install.heartbeatMs = 1000;
    install.sacnPriority = 90;
    install.tags = {"network", "install", "sacn"};
    out.push_back(install);

    AdapterProfile concert = make("concert-redundant", "Concert redundant (sACN)", K::Sacn);
    concert.description = "Full-rate sACN; pair with a backup route per universe.";
    concert.universeCount = 16;
    concert.refreshHz = 44;
    concert.sacnPriority = 150;
    concert.redundantBackupRecommended = true;
    concert.tags = {"network", "concert", "redundant"};
    out.push_back(concert);

    return out;
}

std::optional<AdapterProfile> builtinProfileFor(hal::AdapterKind k) {
    for (const AdapterProfile& p : builtinProfiles())
        if (p.kind == k) return p;  // first baseline per kind wins
    return std::nullopt;
}

std::vector<Issue> checkCompatibility(const AdapterProfile& p,
                                      const hal::DeviceDescriptor& device) {
    std::vector<Issue> out;
    if (p.kind != device.kind)
        out.push_back(err("profile-kind-mismatch",
                          "profile is for " + std::string(adapterKindKey(p.kind)) +
                              " but device is " + adapterKindKey(device.kind),
                          device.id));
    if (p.rdmEnabled && !device.supportsRdm)
        out.push_back(err("profile-rdm-unsupported",
                          "profile enables RDM but the device does not report RDM support",
                          device.id));
    if (device.universeCount < p.universeCount)
        out.push_back(warn("profile-universes-short",
                           "device offers " + std::to_string(device.universeCount) +
                               " universe(s), profile wants " +
                               std::to_string(p.universeCount),
                           device.id));
    return out;
}

std::vector<FieldChange> diffProfiles(const AdapterProfile& a, const AdapterProfile& b) {
    std::vector<FieldChange> out;
    const auto cmp = [&out](const char* field, const std::string& x, const std::string& y) {
        if (x != y) out.push_back({field, x, y});
    };
    cmp("id", a.id, b.id);
    cmp("name", a.name, b.name);
    cmp("description", a.description, b.description);
    cmp("kind", adapterKindKey(a.kind), adapterKindKey(b.kind));
    cmp("universeCount", std::to_string(a.universeCount), std::to_string(b.universeCount));
    cmp("refreshHz", std::to_string(a.refreshHz), std::to_string(b.refreshHz));
    cmp("refreshMode", refreshModeName(a.refreshMode), refreshModeName(b.refreshMode));
    cmp("heartbeatMs", std::to_string(a.heartbeatMs), std::to_string(b.heartbeatMs));
    cmp("breakUs", std::to_string(a.breakUs), std::to_string(b.breakUs));
    cmp("mabUs", std::to_string(a.mabUs), std::to_string(b.mabUs));
    cmp("slots", std::to_string(a.slots), std::to_string(b.slots));
    cmp("sacnPriority", std::to_string(a.sacnPriority), std::to_string(b.sacnPriority));
    cmp("supportsRdm", boolText(a.supportsRdm), boolText(b.supportsRdm));
    cmp("rdmEnabled", boolText(a.rdmEnabled), boolText(b.rdmEnabled));
    cmp("mergeMode", mergeModeName(a.mergeMode), mergeModeName(b.mergeMode));
    cmp("failSafe", failSafeModeName(a.failSafe), failSafeModeName(b.failSafe));
    cmp("fadeToBlackMs", std::to_string(a.fadeToBlackMs), std::to_string(b.fadeToBlackMs));
    cmp("redundantBackupRecommended", boolText(a.redundantBackupRecommended),
        boolText(b.redundantBackupRecommended));
    cmp("tags", join(a.tags, ";"), join(b.tags, ";"));
    cmp("builtIn", boolText(a.builtIn), boolText(b.builtIn));
    return out;
}

std::string serializeProfile(const AdapterProfile& p) {
    std::string s = "# LUMEN adapter profile (planning data; never enables output)\n";
    const auto kv = [&s](const char* key, const std::string& value) {
        s += key;
        s += '=';
        s += value;
        s += '\n';
    };
    kv("id", p.id);
    kv("name", p.name);
    kv("description", p.description);
    kv("kind", adapterKindKey(p.kind));
    kv("universeCount", std::to_string(p.universeCount));
    kv("refreshHz", std::to_string(p.refreshHz));
    kv("refreshMode", refreshModeName(p.refreshMode));
    kv("heartbeatMs", std::to_string(p.heartbeatMs));
    kv("breakUs", std::to_string(p.breakUs));
    kv("mabUs", std::to_string(p.mabUs));
    kv("slots", std::to_string(p.slots));
    kv("sacnPriority", std::to_string(p.sacnPriority));
    kv("supportsRdm", boolText(p.supportsRdm));
    kv("rdmEnabled", boolText(p.rdmEnabled));
    kv("mergeMode", mergeModeName(p.mergeMode));
    kv("failSafe", failSafeModeName(p.failSafe));
    kv("fadeToBlackMs", std::to_string(p.fadeToBlackMs));
    kv("redundantBackupRecommended", boolText(p.redundantBackupRecommended));
    kv("tags", join(p.tags, ";"));
    kv("builtIn", boolText(p.builtIn));
    return s;
}

std::optional<AdapterProfile> deserializeProfile(const std::string& text, std::string* error) {
    AdapterProfile p;
    std::set<std::string> seen;
    for (const std::string& rawLine : split(text, '\n')) {
        const std::string line = trim(rawLine);
        if (line.empty() || line[0] == '#') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            fail(error, "expected key=value line: " + line);
            return std::nullopt;
        }
        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        if (!seen.insert(key).second) {
            fail(error, "duplicate key: " + key);
            return std::nullopt;
        }
        const auto badValue = [&]() {
            fail(error, "invalid value for " + key + ": " + value);
            return std::nullopt;
        };
        if (key == "id") p.id = value;
        else if (key == "name") p.name = value;
        else if (key == "description") p.description = value;
        else if (key == "kind") {
            auto k = adapterKindFromKey(value);
            if (!k) return badValue();
            p.kind = *k;
        } else if (key == "universeCount") { if (!parseInt(value, p.universeCount)) return badValue(); }
        else if (key == "refreshHz") { if (!parseInt(value, p.refreshHz)) return badValue(); }
        else if (key == "refreshMode") {
            auto m = refreshModeFromName(value);
            if (!m) return badValue();
            p.refreshMode = *m;
        } else if (key == "heartbeatMs") { if (!parseInt(value, p.heartbeatMs)) return badValue(); }
        else if (key == "breakUs") { if (!parseInt(value, p.breakUs)) return badValue(); }
        else if (key == "mabUs") { if (!parseInt(value, p.mabUs)) return badValue(); }
        else if (key == "slots") { if (!parseInt(value, p.slots)) return badValue(); }
        else if (key == "sacnPriority") { if (!parseInt(value, p.sacnPriority)) return badValue(); }
        else if (key == "supportsRdm") { if (!parseBool(value, p.supportsRdm)) return badValue(); }
        else if (key == "rdmEnabled") { if (!parseBool(value, p.rdmEnabled)) return badValue(); }
        else if (key == "mergeMode") {
            auto m = mergeModeFromName(value);
            if (!m) return badValue();
            p.mergeMode = *m;
        } else if (key == "failSafe") {
            auto m = failSafeModeFromName(value);
            if (!m) return badValue();
            p.failSafe = *m;
        } else if (key == "fadeToBlackMs") { if (!parseInt(value, p.fadeToBlackMs)) return badValue(); }
        else if (key == "redundantBackupRecommended") {
            if (!parseBool(value, p.redundantBackupRecommended)) return badValue();
        } else if (key == "tags") {
            p.tags.clear();
            if (!value.empty())
                for (const std::string& t : split(value, ';')) p.tags.push_back(trim(t));
        } else if (key == "builtIn") { if (!parseBool(value, p.builtIn)) return badValue(); }
        else {
            fail(error, "unknown key: " + key);
            return std::nullopt;
        }
    }
    if (!seen.count("id") || !seen.count("kind")) {
        fail(error, "profile text must define at least id and kind");
        return std::nullopt;
    }
    const std::vector<Issue> issues = validateProfile(p);
    if (hasErrors(issues)) {
        fail(error, issues.front().message);
        return std::nullopt;
    }
    return p;
}

ProfileLibrary ProfileLibrary::withBuiltins() {
    ProfileLibrary lib;
    for (AdapterProfile& p : builtinProfiles()) lib.profiles_.push_back(std::move(p));
    return lib;
}

bool ProfileLibrary::add(AdapterProfile profile, std::string* error) {
    if (find(profile.id)) return fail(error, "duplicate profile id: " + profile.id);
    const std::vector<Issue> issues = validateProfile(profile);
    if (hasErrors(issues)) return fail(error, issues.front().message);
    profiles_.push_back(std::move(profile));
    return true;
}

bool ProfileLibrary::update(AdapterProfile profile, std::string* error) {
    for (AdapterProfile& existing : profiles_) {
        if (existing.id != profile.id) continue;
        const std::vector<Issue> issues = validateProfile(profile);
        if (hasErrors(issues)) return fail(error, issues.front().message);
        profile.builtIn = existing.builtIn;  // flag is not user-editable
        existing = std::move(profile);
        return true;
    }
    return fail(error, "unknown profile id: " + profile.id);
}

bool ProfileLibrary::remove(const std::string& id, std::string* error) {
    for (auto it = profiles_.begin(); it != profiles_.end(); ++it) {
        if (it->id != id) continue;
        if (it->builtIn)
            return fail(error, "built-in profiles cannot be removed; duplicate to customize");
        profiles_.erase(it);
        return true;
    }
    return fail(error, "unknown profile id: " + id);
}

bool ProfileLibrary::duplicate(const std::string& id, const std::string& newId,
                               const std::string& newName, std::string* error) {
    const AdapterProfile* src = find(id);
    if (!src) return fail(error, "unknown profile id: " + id);
    AdapterProfile copy = *src;
    copy.id = newId;
    copy.name = newName;
    copy.builtIn = false;
    return add(std::move(copy), error);
}

const AdapterProfile* ProfileLibrary::find(const std::string& id) const {
    for (const AdapterProfile& p : profiles_)
        if (p.id == id) return &p;
    return nullptr;
}

std::vector<AdapterProfile> ProfileLibrary::all() const {
    std::vector<AdapterProfile> out = profiles_;
    std::sort(out.begin(), out.end(),
              [](const AdapterProfile& a, const AdapterProfile& b) { return a.id < b.id; });
    return out;
}

std::vector<AdapterProfile> ProfileLibrary::byKind(hal::AdapterKind k) const {
    std::vector<AdapterProfile> out;
    for (const AdapterProfile& p : all())
        if (p.kind == k) out.push_back(p);
    return out;
}

std::vector<AdapterProfile> ProfileLibrary::search(const std::string& query) const {
    std::vector<AdapterProfile> out;
    for (const AdapterProfile& p : all()) {
        bool hit = containsNoCase(p.id, query) || containsNoCase(p.name, query) ||
                   containsNoCase(p.description, query);
        for (const std::string& tag : p.tags) hit = hit || containsNoCase(tag, query);
        if (hit) out.push_back(p);
    }
    return out;
}

}  // namespace lumen::hal2
