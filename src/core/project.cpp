#include "lumen/core/project.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lumen::core {
namespace fs = std::filesystem;
using json::Value;

namespace {
Value valuesToJson(const AttributeValues& values) {
    Value obj(Value::Object{});
    for (const auto& [fid, attrs] : values) {
        Value a(Value::Object{});
        for (const auto& [attr, v] : attrs) a.set(attr, Value(v));
        obj.set(std::to_string(fid), std::move(a));
    }
    return obj;
}
AttributeValues valuesFromJson(const Value* v) {
    AttributeValues out;
    if (!v || !v->isObject()) return out;
    for (const auto& [fidStr, attrs] : v->asObject()) {
        int fid = 0;
        try { fid = std::stoi(fidStr); } catch (...) { continue; }
        if (!attrs.isObject()) continue;
        for (const auto& [attr, val] : attrs.asObject())
            out[fid][attr] = val.asNumber();
    }
    return out;
}
std::string readFile(const std::string& path, std::string& error) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec); // stat BEFORE reading (F1)
    if (ec) { error = "cannot read " + path; return {}; }
    if (size > kMaxProjectFileBytes) {
        error = "file too large: " + path + " is " + std::to_string(size) +
                " bytes, cap is " + std::to_string(kMaxProjectFileBytes) +
                " bytes (kMaxProjectFileBytes)";
        return {};
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) { error = "cannot read " + path; return {}; }
    std::string text(static_cast<std::size_t>(size), '\0');
    if (size > 0) in.read(text.data(), static_cast<std::streamsize>(size));
    if (static_cast<std::uintmax_t>(in.gcount()) != size || in.peek() != EOF) {
        error = "cannot read " + path; // truncated or grew after stat
        return {};
    }
    return text;
}
ProjectResult writeAtomic(const std::string& path, const std::string& content) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return ProjectResult::fail("cannot open temp file " + tmp);
        out << content;
        out.flush();
        if (!out) return ProjectResult::fail("write failed for " + tmp);
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) { // some filesystems refuse rename-over; fall back to remove+rename
        fs::remove(path, ec);
        ec.clear();
        fs::rename(tmp, path, ec);
        if (ec) return ProjectResult::fail("rename failed: " + ec.message());
    }
    return ProjectResult::success();
}
const char* scopeName(PresetScope s) {
    switch (s) {
        case PresetScope::Global: return "global";
        case PresetScope::Universal: return "universal";
        default: return "selective";
    }
}
PresetScope scopeFromName(const std::string& s) {
    if (s == "global") return PresetScope::Global;
    if (s == "universal") return PresetScope::Universal;
    return PresetScope::Selective;
}
} // namespace

std::string Project::checksum(const std::string& payload) {
    std::uint64_t h = 1469598103934665603ull; // FNV-1a 64 offset basis
    for (unsigned char c : payload) { h ^= c; h *= 1099511628211ull; }
    char buf[32];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

Value Project::toJson() const {
    Value payload(Value::Object{});
    payload.set("name", Value(name));

    Value profiles(Value::Array{});
    for (const auto& p : patch.profiles()) {
        Value modes(Value::Array{});
        for (const auto& m : p.modes) {
            Value channels(Value::Array{});
            for (const auto& c : m.channels) {
                Value ch(Value::Object{});
                ch.set("attribute", Value(c.attribute));
                ch.set("bits", Value(c.bits));
                ch.set("default", Value(c.defaultValue));
                channels.push(std::move(ch));
            }
            Value mode(Value::Object{});
            mode.set("name", Value(m.name));
            mode.set("channels", std::move(channels));
            modes.push(std::move(mode));
        }
        Value prof(Value::Object{});
        prof.set("id", Value(p.id));
        prof.set("manufacturer", Value(p.manufacturer));
        prof.set("name", Value(p.name));
        prof.set("modes", std::move(modes));
        profiles.push(std::move(prof));
    }
    payload.set("profiles", std::move(profiles));

    Value fixtures(Value::Array{});
    for (const auto& f : patch.fixtures()) {
        Value fx(Value::Object{});
        fx.set("id", Value(f.id));
        fx.set("name", Value(f.name));
        fx.set("profileId", Value(f.profileId));
        fx.set("mode", Value(f.modeName));
        fx.set("universe", Value(f.universe));
        fx.set("address", Value(f.address));
        fixtures.push(std::move(fx));
    }
    payload.set("fixtures", std::move(fixtures));

    Value groups(Value::Array{});
    for (const auto& g : patch.groups()) {
        Value ids(Value::Array{});
        for (int id : g.fixtureIds) ids.push(Value(id));
        Value gr(Value::Object{});
        gr.set("id", Value(g.id));
        gr.set("name", Value(g.name));
        gr.set("fixtureIds", std::move(ids));
        groups.push(std::move(gr));
    }
    payload.set("groups", std::move(groups));

    Value presets(Value::Array{});
    for (const auto& p : console.presets.presets()) {
        Value pr(Value::Object{});
        pr.set("id", Value(p.id));
        pr.set("name", Value(p.name));
        pr.set("pool", Value(p.pool));
        pr.set("scope", Value(scopeName(p.scope)));
        pr.set("values", valuesToJson(p.values));
        presets.push(std::move(pr));
    }
    payload.set("presets", std::move(presets));

    Value sequences(Value::Array{});
    for (const auto& [id, seq] : console.sequences) {
        Value cues(Value::Array{});
        for (const auto& c : seq.cues()) {
            Value cu(Value::Object{});
            cu.set("number", Value(c.number));
            cu.set("name", Value(c.name));
            cu.set("fadeIn", Value(c.fadeIn));
            cu.set("fadeOut", Value(c.fadeOut));
            cu.set("delay", Value(c.delay));
            cu.set("follow", Value(c.follow));
            cu.set("followTime", Value(c.followTime));
            cu.set("values", valuesToJson(c.values));
            cues.push(std::move(cu));
        }
        Value sq(Value::Object{});
        sq.set("id", Value(id));
        sq.set("name", Value(seq.name));
        sq.set("tracking", Value(seq.tracking));
        sq.set("cues", std::move(cues));
        sequences.push(std::move(sq));
    }
    payload.set("sequences", std::move(sequences));

    Value executors(Value::Array{});
    for (const auto& e : console.executors.executors()) {
        Value ex(Value::Object{});
        ex.set("id", Value(e.id));
        ex.set("page", Value(e.page));
        ex.set("name", Value(e.name));
        ex.set("sequenceId", Value(e.sequenceId));
        ex.set("fader", Value(e.fader));
        executors.push(std::move(ex));
    }
    payload.set("executors", std::move(executors));
    payload.set("activeSequenceId", Value(console.activeSequenceId));
    if (!executorState.empty())
        payload.set("executorState", Value(executorState));

    Value envelope(Value::Object{});
    envelope.set("format", Value("lumen"));
    envelope.set("version", Value(kProjectVersion));
    envelope.set("checksum", Value(checksum(payload.dump(false))));
    envelope.set("payload", std::move(payload));
    return envelope;
}

ProjectResult Project::migrate(Value& payload, int fromVersion) {
    // Migration stub: v0 payloads lacked "executors"/"activeSequenceId".
    if (fromVersion < 0) return ProjectResult::fail("invalid project version");
    if (fromVersion > kProjectVersion)
        return ProjectResult::fail("project version " + std::to_string(fromVersion) +
                                   " is newer than supported " + std::to_string(kProjectVersion));
    if (fromVersion == 0) {
        if (!payload.find("executors")) payload.set("executors", Value(Value::Array{}));
        if (!payload.find("activeSequenceId")) payload.set("activeSequenceId", Value(1));
        if (!payload.find("presets")) payload.set("presets", Value(Value::Array{}));
        if (!payload.find("groups")) payload.set("groups", Value(Value::Array{}));
    }
    return ProjectResult::success();
}

ProjectResult Project::fromJson(const Value& envelope) {
    if (!envelope.isObject()) return ProjectResult::fail("project root is not an object");
    const Value* format = envelope.find("format");
    if (!format || format->asString() != "lumen") return ProjectResult::fail("not a .lumen project");
    const int version = envelope.find("version") ? envelope.find("version")->asInt(-1) : -1;
    const Value* payloadPtr = envelope.find("payload");
    if (!payloadPtr || !payloadPtr->isObject()) return ProjectResult::fail("missing payload");
    Value payload = *payloadPtr;
    if (const Value* sum = envelope.find("checksum")) {
        if (sum->asString() != checksum(payload.dump(false)))
            return ProjectResult::fail("checksum mismatch (file corrupted or modified)");
    }
    if (auto r = migrate(payload, version); !r.ok) return r;

    Project fresh;
    fresh.name = payload.find("name") ? payload.find("name")->asString("Untitled Show") : "Untitled Show";

    if (const Value* profiles = payload.find("profiles"))
        for (const auto& p : profiles->asArray()) {
            FixtureProfile prof;
            prof.id = p.find("id") ? p.find("id")->asString() : "";
            prof.manufacturer = p.find("manufacturer") ? p.find("manufacturer")->asString() : "";
            prof.name = p.find("name") ? p.find("name")->asString() : "";
            if (const Value* modes = p.find("modes"))
                for (const auto& m : modes->asArray()) {
                    FixtureMode mode;
                    mode.name = m.find("name") ? m.find("name")->asString() : "";
                    if (const Value* channels = m.find("channels"))
                        for (const auto& c : channels->asArray()) {
                            ChannelDef ch;
                            ch.attribute = c.find("attribute") ? c.find("attribute")->asString() : "";
                            ch.bits = c.find("bits") ? c.find("bits")->asInt(8) : 8;
                            ch.defaultValue = c.find("default") ? c.find("default")->asNumber() : 0.0;
                            mode.channels.push_back(std::move(ch));
                        }
                    prof.modes.push_back(std::move(mode));
                }
            if (auto r = fresh.patch.addProfile(std::move(prof)); !r.ok)
                return ProjectResult::fail("bad profile: " + r.error);
        }

    std::vector<FixtureInstance> fixtures;
    if (const Value* fx = payload.find("fixtures"))
        for (const auto& f : fx->asArray()) {
            FixtureInstance inst;
            inst.id = f.find("id") ? f.find("id")->asInt() : 0;
            inst.name = f.find("name") ? f.find("name")->asString() : "";
            inst.profileId = f.find("profileId") ? f.find("profileId")->asString() : "";
            inst.modeName = f.find("mode") ? f.find("mode")->asString() : "";
            inst.universe = f.find("universe") ? f.find("universe")->asInt(1) : 1;
            inst.address = f.find("address") ? f.find("address")->asInt(1) : 1;
            fixtures.push_back(std::move(inst));
        }
    if (auto r = fresh.patch.patchBatch(fixtures); !r.ok)
        return ProjectResult::fail("bad patch: " + r.error);
    fresh.patch.clearHistory();

    if (const Value* groups = payload.find("groups"))
        for (const auto& g : groups->asArray()) {
            std::vector<int> ids;
            if (const Value* arr = g.find("fixtureIds"))
                for (const auto& id : arr->asArray()) ids.push_back(id.asInt());
            const int gid = g.find("id") ? g.find("id")->asInt() : 0;
            const std::string gname = g.find("name") ? g.find("name")->asString() : "";
            if (auto r = fresh.patch.createGroup(gid, gname, ids); !r.ok)
                return ProjectResult::fail("bad group: " + r.error);
        }
    fresh.patch.clearHistory();

    std::vector<Preset> presets;
    if (const Value* arr = payload.find("presets"))
        for (const auto& p : arr->asArray()) {
            Preset preset;
            preset.id = p.find("id") ? p.find("id")->asInt() : 0;
            preset.name = p.find("name") ? p.find("name")->asString() : "";
            preset.pool = p.find("pool") ? p.find("pool")->asString("GENERAL") : "GENERAL";
            preset.scope = scopeFromName(p.find("scope") ? p.find("scope")->asString() : "");
            preset.values = valuesFromJson(p.find("values"));
            presets.push_back(std::move(preset));
        }
    fresh.console.presets.setPresets(std::move(presets));

    if (const Value* arr = payload.find("sequences"))
        for (const auto& s : arr->asArray()) {
            const int id = s.find("id") ? s.find("id")->asInt(1) : 1;
            Sequence& seq = fresh.console.sequence(id);
            seq.name = s.find("name") ? s.find("name")->asString() : seq.name;
            seq.tracking = s.find("tracking") ? s.find("tracking")->asBool(true) : true;
            if (const Value* cues = s.find("cues"))
                for (const auto& c : cues->asArray()) {
                    Cue cue;
                    cue.number = c.find("number") ? c.find("number")->asInt(1) : 1;
                    cue.name = c.find("name") ? c.find("name")->asString() : "";
                    cue.fadeIn = c.find("fadeIn") ? c.find("fadeIn")->asNumber() : 0.0;
                    cue.fadeOut = c.find("fadeOut") ? c.find("fadeOut")->asNumber() : 0.0;
                    cue.delay = c.find("delay") ? c.find("delay")->asNumber() : 0.0;
                    cue.follow = c.find("follow") ? c.find("follow")->asBool() : false;
                    cue.followTime = c.find("followTime") ? c.find("followTime")->asNumber() : 0.0;
                    cue.values = valuesFromJson(c.find("values"));
                    seq.addCue(std::move(cue));
                }
        }

    std::vector<Executor> executors;
    if (const Value* arr = payload.find("executors"))
        for (const auto& e : arr->asArray()) {
            Executor ex;
            ex.id = e.find("id") ? e.find("id")->asInt(1) : 1;
            ex.page = e.find("page") ? e.find("page")->asInt(1) : 1;
            ex.name = e.find("name") ? e.find("name")->asString() : "";
            ex.sequenceId = e.find("sequenceId") ? e.find("sequenceId")->asInt() : 0;
            ex.fader = e.find("fader") ? e.find("fader")->asNumber() : 0.0;
            executors.push_back(std::move(ex));
        }
    fresh.console.executors.setExecutors(std::move(executors));
    fresh.console.activeSequenceId =
        payload.find("activeSequenceId") ? payload.find("activeSequenceId")->asInt(1) : 1;
    fresh.executorState = payload.find("executorState")
                              ? payload.find("executorState")->asString()
                              : "";

    *this = std::move(fresh);
    return ProjectResult::success();
}

std::string Project::serialize(bool pretty) const { return toJson().dump(pretty); }
ProjectResult Project::deserialize(const std::string& text) {
    auto parsed = json::parse(text);
    if (!parsed.ok)
        return ProjectResult::fail("JSON parse error at offset " +
                                   std::to_string(parsed.errorOffset) + ": " + parsed.error);
    return fromJson(parsed.value);
}
ProjectResult Project::save(const std::string& path) const { return writeAtomic(path, serialize(true)); }
ProjectResult Project::load(const std::string& path) {
    std::string error;
    const std::string text = readFile(path, error);
    if (!error.empty()) return ProjectResult::fail(error);
    return deserialize(text);
}
ProjectResult Project::autosave(const std::string& path) const {
    return writeAtomic(path + ".autosave", serialize(true));
}
bool Project::hasRecovery(const std::string& path) {
    std::error_code ec;
    return fs::exists(path + ".autosave", ec);
}
ProjectResult Project::recover(const std::string& path) { return load(path + ".autosave"); }
void Project::clearAutosave(const std::string& path) {
    std::error_code ec;
    fs::remove(path + ".autosave", ec);
}

Project Project::demoShow() {
    Project p;
    p.name = "LUMEN Demo Show";
    p.patch.addProfile(makeDimmerProfile());
    p.patch.addProfile(makeRgbwProfile());
    p.patch.addProfile(makeMovingHeadProfile());

    std::vector<FixtureInstance> fixtures;
    for (int i = 1; i <= 6; ++i)  // front dimmers U1 @1..6
        fixtures.push_back({i, "Front " + std::to_string(i), "generic-dimmer", "1ch", 1, i});
    for (int i = 0; i < 4; ++i)   // RGBW washes U1 @101,106,111,116
        fixtures.push_back({11 + i, "Wash " + std::to_string(i + 1), "generic-rgbw", "5ch", 1, 101 + i * 5});
    for (int i = 0; i < 4; ++i)   // moving spots U2 @1,11,21,31 (footprint 11)
        fixtures.push_back({21 + i, "Spot " + std::to_string(i + 1), "generic-spot", "standard", 2, 1 + i * 11});
    p.patch.patchBatch(fixtures);
    p.patch.createGroup(1, "Front", {1, 2, 3, 4, 5, 6});
    p.patch.createGroup(2, "Washes", {11, 12, 13, 14});
    p.patch.createGroup(3, "Spots", {21, 22, 23, 24});
    p.patch.clearHistory();

    Preset warm; warm.id = 1; warm.pool = "COLOR"; warm.name = "Warm";
    for (int i = 11; i <= 14; ++i) warm.values[i] = {{"RED", 1.0}, {"GREEN", 0.45}, {"WHITE", 0.3}};
    p.console.presets.store(warm);
    Preset cool; cool.id = 2; cool.pool = "COLOR"; cool.name = "Cool";
    for (int i = 11; i <= 14; ++i) cool.values[i] = {{"BLUE", 1.0}, {"GREEN", 0.3}};
    p.console.presets.store(cool);
    Preset centre; centre.id = 1; centre.pool = "POSITION"; centre.name = "Centre";
    for (int i = 21; i <= 24; ++i) centre.values[i] = {{"PAN", 0.5}, {"TILT", 0.5}};
    p.console.presets.store(centre);

    Sequence& seq = p.console.sequence(1);
    seq.name = "Main";
    seq.tracking = true;
    Cue c1; c1.number = 1; c1.name = "House"; c1.fadeIn = 3.0;
    for (int i = 1; i <= 6; ++i) c1.values[i] = {{"DIMMER", 0.8}};
    seq.addCue(c1);
    Cue c2; c2.number = 2; c2.name = "Opening"; c2.fadeIn = 2.0; c2.follow = true; c2.followTime = 4.0;
    for (int i = 11; i <= 14; ++i) c2.values[i] = {{"DIMMER", 1.0}, {"RED", 1.0}, {"BLUE", 0.2}};
    for (int i = 21; i <= 24; ++i) c2.values[i] = {{"DIMMER", 1.0}, {"PAN", 0.5}, {"TILT", 0.4}};
    seq.addCue(c2);
    Cue c3; c3.number = 3; c3.name = "Finale"; c3.fadeIn = 1.0;
    for (int i = 1; i <= 6; ++i) c3.values[i] = {{"DIMMER", 1.0}};
    for (int i = 11; i <= 14; ++i) c3.values[i] = {{"DIMMER", 1.0}, {"WHITE", 1.0}};
    seq.addCue(c3);

    Executor main; main.id = 1; main.page = 1; main.name = "Main"; main.sequenceId = 1; main.fader = 1.0;
    p.console.executors.assign(main);
    Executor house; house.id = 2; house.page = 1; house.name = "House"; house.sequenceId = 1; house.fader = 0.0;
    p.console.executors.assign(house);
    p.console.activeSequenceId = 1;
    return p;
}

} // namespace lumen::core
