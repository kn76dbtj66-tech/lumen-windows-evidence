// LUMEN Teach AI core: profiles, feedback, adapter training/eval, explain.
#include "lumen/teach/teach.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>

#include "lumen/core/json.hpp"

namespace lumen::teach {
namespace {
using lumen::core::json::Value;
namespace json = lumen::core::json;

double clamp01(double x) { return std::clamp(x, 0.0, 1.0); }
bool finiteIn01(double x) { return std::isfinite(x) && x >= 0.0 && x <= 1.0; }
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}
Value arrOf(const double* p, std::size_t n) {
    Value::Array a;
    for (std::size_t i = 0; i < n; ++i) a.push_back(Value(p[i]));
    return Value(std::move(a));
}
template <std::size_t N>
bool readArr(const Value& obj, const char* key, std::array<double, N>& out) {
    const Value* v = obj.find(key);
    if (!v || !v->isArray() || v->asArray().size() != N) return false;
    for (std::size_t i = 0; i < N; ++i) {
        if (!v->asArray()[i].isNumber()) return false;
        out[i] = v->asArray()[i].asNumber();
    }
    return true;
}
std::string fmt(const char* pattern, double a, double b = 0) {
    char buf[160];
    std::snprintf(buf, sizeof buf, pattern, a, b);
    return buf;
}
}  // namespace

std::uint64_t fnv1a(const std::string& data) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : data) { h ^= c; h *= 1099511628211ull; }
    return h;
}
std::string fnv1aHex(const std::string& data) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx",
                  static_cast<unsigned long long>(fnv1a(data)));
    return buf;
}
double sigmoid(double x) {
    if (x >= 0) { double z = std::exp(-x); return 1.0 / (1.0 + z); }
    double z = std::exp(x);
    return z / (1.0 + z);
}

const std::array<const char*, kSceneDim>& sceneFeatureNames() {
    static const std::array<const char*, kSceneDim> names = {
        "warmth", "saturation", "intensity", "contrast",
        "movement_amplitude", "movement_speed", "spread", "strobe",
        "beam_sharpness", "haze", "color_variety", "symmetry"};
    return names;
}
const std::array<const char*, kContextDim>& contextFeatureNames() {
    static const std::array<const char*, kContextDim> names = {
        "energy", "tension", "tempo", "chorus", "breakdown", "crowd"};
    return names;
}
int sceneFeatureIndex(const std::string& name) {
    for (int i = 0; i < kSceneDim; ++i)
        if (name == sceneFeatureNames()[i]) return i;
    return -1;
}
int contextFeatureIndex(const std::string& name) {
    for (int i = 0; i < kContextDim; ++i)
        if (name == contextFeatureNames()[i]) return i;
    return -1;
}

// ------------------------------------------------------------------ scenes
double SceneFeatures::get(const std::string& name) const {
    int i = sceneFeatureIndex(name);
    if (i < 0) throw std::invalid_argument("unknown scene feature: " + name);
    return v[static_cast<std::size_t>(i)];
}
void SceneFeatures::set(const std::string& name, double value) {
    int i = sceneFeatureIndex(name);
    if (i < 0) throw std::invalid_argument("unknown scene feature: " + name);
    v[static_cast<std::size_t>(i)] = clamp01(value);
}
bool SceneFeatures::valid(std::string* error) const {
    for (int i = 0; i < kSceneDim; ++i)
        if (!finiteIn01(v[static_cast<std::size_t>(i)])) {
            if (error) *error = std::string("scene feature out of [0,1]: ") +
                                sceneFeatureNames()[i];
            return false;
        }
    return true;
}
SceneFeatures SceneFeatures::clamped() const {
    SceneFeatures out = *this;
    for (double& x : out.v) x = std::isfinite(x) ? clamp01(x) : 0.0;
    return out;
}
std::string SceneFeatures::toJson() const {
    Value o(Value::Object{});
    for (int i = 0; i < kSceneDim; ++i)
        o.set(sceneFeatureNames()[i], Value(v[static_cast<std::size_t>(i)]));
    return o.dump();
}
std::optional<SceneFeatures> SceneFeatures::fromJson(const std::string& text,
                                                     std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = "scene JSON parse failed: " + parsed.error;
        return std::nullopt;
    }
    SceneFeatures s;
    for (int i = 0; i < kSceneDim; ++i) {
        const Value* f = parsed.value.find(sceneFeatureNames()[i]);
        if (!f || !f->isNumber()) {
            if (error) *error = std::string("missing scene feature: ") +
                                sceneFeatureNames()[i];
            return std::nullopt;
        }
        s.v[static_cast<std::size_t>(i)] = f->asNumber();
    }
    if (!s.valid(error)) return std::nullopt;
    return s;
}

bool ShowContext::valid(std::string* error) const {
    for (int i = 0; i < kContextDim; ++i)
        if (!finiteIn01(v[static_cast<std::size_t>(i)])) {
            if (error) *error = std::string("context feature out of [0,1]: ") +
                                contextFeatureNames()[i];
            return false;
        }
    return true;
}
std::string ShowContext::toJson() const {
    Value o(Value::Object{});
    for (int i = 0; i < kContextDim; ++i)
        o.set(contextFeatureNames()[i], Value(v[static_cast<std::size_t>(i)]));
    o.set("section", Value(section));
    o.set("genre", Value(genre));
    return o.dump();
}
std::optional<ShowContext> ShowContext::fromJson(const std::string& text,
                                                 std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = "context JSON parse failed: " + parsed.error;
        return std::nullopt;
    }
    ShowContext c;
    for (int i = 0; i < kContextDim; ++i) {
        const Value* f = parsed.value.find(contextFeatureNames()[i]);
        if (!f || !f->isNumber()) {
            if (error) *error = std::string("missing context feature: ") +
                                contextFeatureNames()[i];
            return std::nullopt;
        }
        c.v[static_cast<std::size_t>(i)] = f->asNumber();
    }
    if (const Value* s = parsed.value.find("section")) c.section = s->asString();
    if (const Value* g = parsed.value.find("genre")) c.genre = g->asString();
    if (!c.valid(error)) return std::nullopt;
    return c;
}

// ---------------------------------------------------------------- profiles
bool StyleProfile::valid(std::string* error) const {
    auto fail = [&](const std::string& m) { if (error) *error = m; return false; };
    if (id.empty()) return fail("profile id is empty");
    if (name.empty()) return fail("profile name is empty");
    for (double w : weights) if (!std::isfinite(w) || std::abs(w) > 10)
        return fail("profile weight not finite or |w|>10");
    for (double t : targets) if (!finiteIn01(t))
        return fail("profile target out of [0,1]");
    if (!finiteIn01(constraints.maxStrobe) ||
        !finiteIn01(constraints.minIntensity) ||
        !finiteIn01(constraints.maxIntensity) ||
        constraints.minIntensity > constraints.maxIntensity)
        return fail("profile constraints inconsistent");
    return true;
}
std::vector<std::string> StyleProfile::violations(const SceneFeatures& s) const {
    std::vector<std::string> out;
    if (s.get("strobe") > constraints.maxStrobe)
        out.push_back(fmt("strobe %.2f exceeds profile cap %.2f",
                          s.get("strobe"), constraints.maxStrobe));
    if (s.get("intensity") < constraints.minIntensity)
        out.push_back("intensity below profile minimum");
    if (s.get("intensity") > constraints.maxIntensity)
        out.push_back("intensity above profile maximum");
    if (s.get("movement_speed") > constraints.maxMovementSpeed)
        out.push_back("movement_speed above profile maximum");
    if (!constraints.allowBlackoutLooks && s.get("intensity") < 0.02)
        out.push_back("blackout look not allowed by profile");
    return out;
}
std::string StyleProfile::toJson() const {
    Value o(Value::Object{});
    o.set("id", Value(id)); o.set("name", Value(name));
    o.set("author", Value(author)); o.set("description", Value(description));
    Value::Array tags;
    for (auto& t : this->tags) tags.push_back(Value(t));
    o.set("tags", Value(std::move(tags)));
    o.set("weights", arrOf(weights.data(), kSceneDim));
    o.set("targets", arrOf(targets.data(), kSceneDim));
    Value c(Value::Object{});
    c.set("max_strobe", Value(constraints.maxStrobe));
    c.set("min_intensity", Value(constraints.minIntensity));
    c.set("max_intensity", Value(constraints.maxIntensity));
    c.set("max_movement_speed", Value(constraints.maxMovementSpeed));
    c.set("allow_blackout_looks", Value(constraints.allowBlackoutLooks));
    o.set("constraints", c);
    o.set("version", Value(version));
    o.set("parent_id", Value(parentId));
    o.set("created_at", Value(static_cast<double>(createdAt)));
    o.set("updated_at", Value(static_cast<double>(updatedAt)));
    o.set("feedback_count", Value(feedbackCount));
    o.set("confidence", Value(confidence));
    return o.dump();
}
std::optional<StyleProfile> StyleProfile::fromJson(const std::string& text,
                                                   std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = "profile JSON parse failed: " + parsed.error;
        return std::nullopt;
    }
    const Value& o = parsed.value;
    StyleProfile p;
    auto str = [&](const char* k) {
        const Value* v = o.find(k); return v ? v->asString() : std::string{};
    };
    p.id = str("id"); p.name = str("name"); p.author = str("author");
    p.description = str("description"); p.parentId = str("parent_id");
    if (const Value* t = o.find("tags"); t && t->isArray())
        for (auto& e : t->asArray()) p.tags.push_back(e.asString());
    if (!readArr(o, "weights", p.weights) || !readArr(o, "targets", p.targets)) {
        if (error) *error = "profile weights/targets missing or wrong size";
        return std::nullopt;
    }
    if (const Value* c = o.find("constraints"); c && c->isObject()) {
        auto num = [&](const char* k, double d) {
            const Value* v = c->find(k); return v ? v->asNumber(d) : d;
        };
        p.constraints.maxStrobe = num("max_strobe", 0.8);
        p.constraints.minIntensity = num("min_intensity", 0.0);
        p.constraints.maxIntensity = num("max_intensity", 1.0);
        p.constraints.maxMovementSpeed = num("max_movement_speed", 1.0);
        if (const Value* b = c->find("allow_blackout_looks"))
            p.constraints.allowBlackoutLooks = b->asBool(true);
    }
    if (const Value* v = o.find("version")) p.version = v->asInt(1);
    if (const Value* v = o.find("created_at")) p.createdAt = static_cast<std::int64_t>(v->asNumber());
    if (const Value* v = o.find("updated_at")) p.updatedAt = static_cast<std::int64_t>(v->asNumber());
    if (const Value* v = o.find("feedback_count")) p.feedbackCount = v->asInt();
    if (const Value* v = o.find("confidence")) p.confidence = v->asNumber();
    if (!p.valid(error)) return std::nullopt;
    return p;
}

std::vector<StyleProfile> ProfileStore::builtinPresets() {
    auto make = [](const char* id, const char* name, const char* desc,
                   std::vector<std::string> tags,
                   std::array<double, kSceneDim> w,
                   std::array<double, kSceneDim> t, double maxStrobe) {
        StyleProfile p;
        p.id = id; p.name = name; p.author = "lumen-builtin";
        p.description = desc; p.tags = std::move(tags);
        p.weights = w; p.targets = t; p.constraints.maxStrobe = maxStrobe;
        return p;
    };
    // Feature order: warmth saturation intensity contrast amp speed spread
    //                strobe sharpness haze variety symmetry
    return {
        make("warm-theatre", "Warm Theatre",
             "Warm, gentle, symmetric looks for theatre and acoustic sets.",
             {"theatre", "acoustic", "warm"},
             {1.2, -0.3, 0.2, -0.4, -0.6, -0.9, 0.3, -2.0, -0.5, 0.2, -0.6, 0.9},
             {0.85, 0.4, 0.6, 0.35, 0.25, 0.2, 0.6, 0.0, 0.35, 0.4, 0.3, 0.85}, 0.15),
        make("festival-pulse", "Festival Pulse",
             "Saturated, fast, high-contrast looks for electronic festivals.",
             {"festival", "edm", "high-energy"},
             {-0.4, 1.2, 0.9, 0.9, 0.8, 1.0, 0.6, 0.5, 0.9, 0.5, 0.7, 0.4},
             {0.35, 0.9, 0.9, 0.85, 0.8, 0.85, 0.8, 0.45, 0.85, 0.65, 0.8, 0.65}, 0.8),
        make("corporate-clean", "Corporate Clean",
             "Bright, neutral, restrained looks for conferences and broadcast.",
             {"corporate", "broadcast", "clean"},
             {0.2, -0.8, 0.7, -0.2, -1.0, -1.2, 0.5, -2.5, -0.2, -0.6, -0.9, 1.0},
             {0.55, 0.25, 0.8, 0.4, 0.1, 0.1, 0.7, 0.0, 0.5, 0.15, 0.2, 0.9}, 0.05),
        make("rock-raw", "Rock Raw",
             "Hard beams, strong contrast, moderate speed for live rock.",
             {"rock", "live", "raw"},
             {0.5, 0.4, 0.8, 1.0, 0.5, 0.3, 0.2, 0.1, 1.1, 0.7, 0.1, 0.2},
             {0.65, 0.6, 0.85, 0.85, 0.6, 0.55, 0.6, 0.25, 0.9, 0.7, 0.45, 0.55}, 0.6),
        make("ambient-minimal", "Ambient Minimal",
             "Slow, spacious, low-intensity looks for ambient and dinner sets.",
             {"ambient", "minimal", "slow"},
             {0.6, -0.2, -0.7, -0.8, -0.4, -1.2, 0.8, -2.5, -0.9, 0.6, -0.4, 0.5},
             {0.7, 0.4, 0.35, 0.25, 0.3, 0.12, 0.85, 0.0, 0.2, 0.7, 0.35, 0.7}, 0.05),
    };
}
void ProfileStore::loadBuiltins() {
    for (auto& p : builtinPresets()) profiles_.emplace(p.id, p);
}
bool ProfileStore::add(StyleProfile profile, std::string* error) {
    if (!profile.valid(error)) return false;
    if (profiles_.count(profile.id)) {
        if (error) *error = "duplicate profile id: " + profile.id;
        return false;
    }
    profiles_.emplace(profile.id, std::move(profile));
    return true;
}
bool ProfileStore::update(const StyleProfile& profile, std::int64_t now,
                          std::string* error) {
    auto it = profiles_.find(profile.id);
    if (it == profiles_.end()) {
        if (error) *error = "unknown profile: " + profile.id;
        return false;
    }
    if (!profile.valid(error)) return false;
    StyleProfile next = profile;
    next.parentId = it->second.parentId;
    next.createdAt = it->second.createdAt;
    next.version = it->second.version + 1;
    next.updatedAt = now;
    it->second = std::move(next);
    return true;
}
bool ProfileStore::remove(const std::string& id) { return profiles_.erase(id) > 0; }
const StyleProfile* ProfileStore::get(const std::string& id) const {
    auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}
std::vector<StyleProfile> ProfileStore::list() const {
    std::vector<StyleProfile> out;
    for (auto& [id, p] : profiles_) out.push_back(p);
    std::sort(out.begin(), out.end(),
              [](const StyleProfile& a, const StyleProfile& b) { return a.name < b.name; });
    return out;
}
std::vector<StyleProfile> ProfileStore::search(const std::string& query) const {
    std::string q = lower(query);
    std::vector<StyleProfile> out;
    for (auto& p : list()) {
        std::string hay = lower(p.name + " " + p.description + " " + p.author);
        for (auto& t : p.tags) hay += " " + lower(t);
        if (q.empty() || hay.find(q) != std::string::npos) out.push_back(p);
    }
    return out;
}
std::vector<StyleProfile> ProfileStore::byTag(const std::string& tag) const {
    std::vector<StyleProfile> out;
    for (auto& p : list())
        if (std::find(p.tags.begin(), p.tags.end(), tag) != p.tags.end())
            out.push_back(p);
    return out;
}
std::optional<StyleProfile> ProfileStore::clone(const std::string& id,
                                                std::string newId,
                                                std::string newName,
                                                std::int64_t now) const {
    const StyleProfile* src = get(id);
    if (!src || newId.empty()) return std::nullopt;
    StyleProfile p = *src;
    p.parentId = id; p.id = std::move(newId); p.name = std::move(newName);
    p.version = 1; p.createdAt = p.updatedAt = now;
    p.feedbackCount = 0; p.confidence = 0.0;
    return p;
}
std::optional<StyleProfile> ProfileStore::merge(const StyleProfile& a,
                                                const StyleProfile& b, double t,
                                                std::string newId,
                                                std::string newName,
                                                std::int64_t now) {
    if (newId.empty() || t < 0 || t > 1) return std::nullopt;
    StyleProfile p;
    p.id = std::move(newId); p.name = std::move(newName);
    p.author = a.author; p.parentId = a.id + "+" + b.id;
    p.description = "Blend of " + a.name + " and " + b.name;
    p.tags = a.tags;
    for (auto& tag : b.tags)
        if (std::find(p.tags.begin(), p.tags.end(), tag) == p.tags.end())
            p.tags.push_back(tag);
    for (int i = 0; i < kSceneDim; ++i) {
        auto j = static_cast<std::size_t>(i);
        p.weights[j] = (1 - t) * a.weights[j] + t * b.weights[j];
        p.targets[j] = (1 - t) * a.targets[j] + t * b.targets[j];
    }
    // Stricter constraints win: merging never loosens a safety cap.
    p.constraints.maxStrobe = std::min(a.constraints.maxStrobe, b.constraints.maxStrobe);
    p.constraints.minIntensity = std::max(a.constraints.minIntensity, b.constraints.minIntensity);
    p.constraints.maxIntensity = std::min(a.constraints.maxIntensity, b.constraints.maxIntensity);
    p.constraints.maxMovementSpeed =
        std::min(a.constraints.maxMovementSpeed, b.constraints.maxMovementSpeed);
    p.constraints.allowBlackoutLooks =
        a.constraints.allowBlackoutLooks && b.constraints.allowBlackoutLooks;
    p.createdAt = p.updatedAt = now;
    if (!p.valid()) return std::nullopt;
    return p;
}
ProfileDiff ProfileStore::diff(const StyleProfile& a, const StyleProfile& b) {
    ProfileDiff d;
    double wd = 0, td = 0;
    for (int i = 0; i < kSceneDim; ++i) {
        auto j = static_cast<std::size_t>(i);
        wd += (a.weights[j] - b.weights[j]) * (a.weights[j] - b.weights[j]);
        td += (a.targets[j] - b.targets[j]) * (a.targets[j] - b.targets[j]);
        if (std::abs(a.weights[j] - b.weights[j]) > 1e-9)
            d.changedWeights.push_back(std::string(sceneFeatureNames()[i]) +
                                       fmt(": %.2f -> %.2f", a.weights[j], b.weights[j]));
    }
    d.weightDistance = std::sqrt(wd);
    d.targetDistance = std::sqrt(td);
    d.constraintsDiffer =
        a.constraints.maxStrobe != b.constraints.maxStrobe ||
        a.constraints.maxIntensity != b.constraints.maxIntensity ||
        a.constraints.minIntensity != b.constraints.minIntensity;
    return d;
}
std::string ProfileStore::toJson() const {
    Value::Array arr;
    for (auto& [id, p] : profiles_) {
        auto parsed = json::parse(p.toJson());
        arr.push_back(parsed.value);
    }
    Value o(Value::Object{});
    o.set("profiles", Value(std::move(arr)));
    return o.dump(true);
}
bool ProfileStore::fromJson(const std::string& text, std::string* error) {
    auto parsed = json::parse(text);
    const Value* arr = parsed.ok ? parsed.value.find("profiles") : nullptr;
    if (!arr || !arr->isArray()) {
        if (error) *error = "profile store JSON missing 'profiles' array";
        return false;
    }
    std::map<std::string, StyleProfile> next;
    for (auto& e : arr->asArray()) {
        auto p = StyleProfile::fromJson(e.dump(), error);
        if (!p) return false;
        if (!next.emplace(p->id, *p).second) {
            if (error) *error = "duplicate profile id in import: " + p->id;
            return false;
        }
    }
    profiles_ = std::move(next);
    return true;
}

// ---------------------------------------------------------------- feedback
const char* toString(FeedbackSource s) {
    switch (s) {
        case FeedbackSource::ApprovedScene: return "approved_scene";
        case FeedbackSource::RejectedScene: return "rejected_scene";
        case FeedbackSource::PairwiseChoice: return "pairwise_choice";
        case FeedbackSource::Rating: return "rating";
        case FeedbackSource::EditDelta: return "edit_delta";
        case FeedbackSource::Annotation: return "annotation";
    }
    return "unknown";
}
std::optional<FeedbackSource> feedbackSourceFromString(const std::string& s) {
    for (auto v : {FeedbackSource::ApprovedScene, FeedbackSource::RejectedScene,
                   FeedbackSource::PairwiseChoice, FeedbackSource::Rating,
                   FeedbackSource::EditDelta, FeedbackSource::Annotation})
        if (s == toString(v)) return v;
    return std::nullopt;
}

bool PreferenceExample::valid(std::string* error) const {
    auto fail = [&](const std::string& m) { if (error) *error = m; return false; };
    if (id.empty()) return fail("example id is empty");
    if (profileId.empty()) return fail("example profileId is empty");
    if (sessionId.empty()) return fail("example sessionId is empty (split group)");
    if (!sceneA.valid(error) || !context.valid(error)) return false;
    if (sceneB && !sceneB->valid(error)) return false;
    if (chosen < -1 || chosen > 1) return fail("chosen must be -1, 0 or 1");
    if (chosen >= 0 && !sceneB) return fail("pairwise choice without sceneB");
    if (labelA < -1 || labelA > 1) return fail("labelA must be -1, 0 or 1");
    if (rating != -1 && !finiteIn01(rating)) return fail("rating out of [0,1]");
    if (!isPairwise() && !isPointwise()) return fail("example carries no label");
    if (!(weight > 0) || !std::isfinite(weight)) return fail("weight must be > 0");
    return true;
}
std::string PreferenceExample::toJson() const {
    Value o(Value::Object{});
    o.set("id", Value(id)); o.set("profile_id", Value(profileId));
    o.set("operator", Value(operatorPseudonym));
    o.set("session_id", Value(sessionId));
    o.set("source", Value(toString(source)));
    o.set("context", json::parse(context.toJson()).value);
    o.set("scene_a", json::parse(sceneA.toJson()).value);
    if (sceneB) o.set("scene_b", json::parse(sceneB->toJson()).value);
    o.set("chosen", Value(chosen)); o.set("label_a", Value(labelA));
    o.set("rating", Value(rating)); o.set("weight", Value(weight));
    o.set("timestamp", Value(static_cast<double>(timestamp)));
    o.set("provenance_id", Value(provenanceId));
    o.set("note", Value(note));
    return o.dump();
}
std::optional<PreferenceExample> PreferenceExample::fromJson(const std::string& text,
                                                            std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = "example JSON parse failed: " + parsed.error;
        return std::nullopt;
    }
    const Value& o = parsed.value;
    PreferenceExample ex;
    auto str = [&](const char* k) {
        const Value* v = o.find(k); return v ? v->asString() : std::string{};
    };
    ex.id = str("id"); ex.profileId = str("profile_id");
    ex.operatorPseudonym = str("operator"); ex.sessionId = str("session_id");
    ex.provenanceId = str("provenance_id"); ex.note = str("note");
    auto src = feedbackSourceFromString(str("source"));
    if (!src) { if (error) *error = "unknown feedback source"; return std::nullopt; }
    ex.source = *src;
    const Value* ctx = o.find("context");
    const Value* sa = o.find("scene_a");
    if (!ctx || !sa) { if (error) *error = "example missing context/scene_a"; return std::nullopt; }
    auto c = ShowContext::fromJson(ctx->dump(), error);
    auto a = SceneFeatures::fromJson(sa->dump(), error);
    if (!c || !a) return std::nullopt;
    ex.context = *c; ex.sceneA = *a;
    if (const Value* sb = o.find("scene_b")) {
        auto b = SceneFeatures::fromJson(sb->dump(), error);
        if (!b) return std::nullopt;
        ex.sceneB = *b;
    }
    if (const Value* v = o.find("chosen")) ex.chosen = v->asInt(-1);
    if (const Value* v = o.find("label_a")) ex.labelA = v->asInt(-1);
    if (const Value* v = o.find("rating")) ex.rating = v->asNumber(-1);
    if (const Value* v = o.find("weight")) ex.weight = v->asNumber(1);
    if (const Value* v = o.find("timestamp")) ex.timestamp = static_cast<std::int64_t>(v->asNumber());
    if (!ex.valid(error)) return std::nullopt;
    return ex;
}

bool FeedbackCollector::add(PreferenceExample ex, std::string* error) {
    if (!ex.valid(error)) return false;
    for (auto& e : examples_)
        if (e.id == ex.id) {
            if (error) *error = "duplicate example id: " + ex.id;
            return false;
        }
    examples_.push_back(std::move(ex));
    return true;
}
namespace {
PreferenceExample baseExample(std::string id, std::string profileId, ShowContext ctx,
                              SceneFeatures scene, std::string sessionId,
                              std::string provenanceId, std::int64_t now,
                              FeedbackSource source) {
    PreferenceExample ex;
    ex.id = std::move(id); ex.profileId = std::move(profileId);
    ex.context = std::move(ctx); ex.sceneA = scene;
    ex.sessionId = std::move(sessionId);
    ex.provenanceId = std::move(provenanceId);
    ex.timestamp = now; ex.source = source;
    return ex;
}
}  // namespace
bool FeedbackCollector::addApproved(std::string id, std::string profileId,
                                    ShowContext ctx, SceneFeatures scene,
                                    std::string sessionId, std::string provenanceId,
                                    std::int64_t now) {
    auto ex = baseExample(std::move(id), std::move(profileId), std::move(ctx), scene,
                          std::move(sessionId), std::move(provenanceId), now,
                          FeedbackSource::ApprovedScene);
    ex.labelA = 1;
    return add(std::move(ex));
}
bool FeedbackCollector::addRejected(std::string id, std::string profileId,
                                    ShowContext ctx, SceneFeatures scene,
                                    std::string sessionId, std::string provenanceId,
                                    std::int64_t now) {
    auto ex = baseExample(std::move(id), std::move(profileId), std::move(ctx), scene,
                          std::move(sessionId), std::move(provenanceId), now,
                          FeedbackSource::RejectedScene);
    ex.labelA = 0;
    return add(std::move(ex));
}
bool FeedbackCollector::addPairwise(std::string id, std::string profileId,
                                    ShowContext ctx, SceneFeatures a, SceneFeatures b,
                                    int chosen, std::string sessionId,
                                    std::string provenanceId, std::int64_t now) {
    auto ex = baseExample(std::move(id), std::move(profileId), std::move(ctx), a,
                          std::move(sessionId), std::move(provenanceId), now,
                          FeedbackSource::PairwiseChoice);
    ex.sceneB = b; ex.chosen = chosen;
    return add(std::move(ex));
}
bool FeedbackCollector::addRating(std::string id, std::string profileId,
                                  ShowContext ctx, SceneFeatures scene, double rating,
                                  std::string sessionId, std::string provenanceId,
                                  std::int64_t now) {
    auto ex = baseExample(std::move(id), std::move(profileId), std::move(ctx), scene,
                          std::move(sessionId), std::move(provenanceId), now,
                          FeedbackSource::Rating);
    ex.rating = rating;
    return add(std::move(ex));
}
bool FeedbackCollector::addEditDelta(std::string id, std::string profileId,
                                     ShowContext ctx, SceneFeatures before,
                                     SceneFeatures after, std::string sessionId,
                                     std::string provenanceId, std::int64_t now,
                                     std::string* error) {
    double dist = 0;
    for (int i = 0; i < kSceneDim; ++i) {
        double d = after.v[static_cast<std::size_t>(i)] - before.v[static_cast<std::size_t>(i)];
        dist += d * d;
    }
    dist = std::sqrt(dist);
    if (dist < 1e-6) {
        if (error) *error = "edit delta is empty (no preference signal)";
        return false;
    }
    auto ex = baseExample(std::move(id), std::move(profileId), std::move(ctx), before,
                          std::move(sessionId), std::move(provenanceId), now,
                          FeedbackSource::EditDelta);
    ex.sceneB = after; ex.chosen = 1;  // edited version preferred
    ex.weight = std::clamp(dist, 0.1, 1.5);
    return add(std::move(ex), error);
}
bool FeedbackCollector::undoLast() {
    if (examples_.empty()) return false;
    examples_.pop_back();
    return true;
}
std::size_t FeedbackCollector::eraseOperator(const std::string& pseudonym) {
    auto before = examples_.size();
    examples_.erase(std::remove_if(examples_.begin(), examples_.end(),
                                   [&](const PreferenceExample& e) {
                                       return e.operatorPseudonym == pseudonym;
                                   }),
                    examples_.end());
    return before - examples_.size();
}
std::size_t FeedbackCollector::eraseSession(const std::string& sessionId) {
    auto before = examples_.size();
    examples_.erase(std::remove_if(examples_.begin(), examples_.end(),
                                   [&](const PreferenceExample& e) {
                                       return e.sessionId == sessionId;
                                   }),
                    examples_.end());
    return before - examples_.size();
}
std::vector<PreferenceExample> FeedbackCollector::forProfile(
    const std::string& profileId) const {
    std::vector<PreferenceExample> out;
    for (auto& e : examples_) if (e.profileId == profileId) out.push_back(e);
    return out;
}
FeedbackCollector::Stats FeedbackCollector::stats() const {
    Stats s;
    std::set<std::string> sessions, operators;
    for (auto& e : examples_) {
        ++s.total;
        if (e.isPairwise()) ++s.pairwise;
        if (e.isPointwise()) ++s.pointwise;
        if (e.labelA == 1) ++s.approved;
        if (e.labelA == 0) ++s.rejected;
        sessions.insert(e.sessionId);
        if (!e.operatorPseudonym.empty()) operators.insert(e.operatorPseudonym);
        ++s.bySource[toString(e.source)];
        if (!e.context.section.empty()) ++s.bySection[e.context.section];
    }
    s.sessions = sessions.size();
    s.operators = operators.size();
    return s;
}
std::string FeedbackCollector::snapshotHash() const {
    std::vector<std::string> parts;
    for (auto& e : examples_) parts.push_back(e.id + ":" + fnv1aHex(e.toJson()));
    std::sort(parts.begin(), parts.end());
    std::string joined;
    for (auto& p : parts) joined += p + "\n";
    return fnv1aHex(joined);
}
std::string FeedbackCollector::toJsonLines() const {
    std::string out;
    for (auto& e : examples_) out += e.toJson() + "\n";
    return out;
}
bool FeedbackCollector::fromJsonLines(const std::string& text, std::string* error) {
    std::vector<PreferenceExample> next;
    std::set<std::string> ids;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto ex = PreferenceExample::fromJson(line, error);
        if (!ex) return false;
        if (!ids.insert(ex->id).second) {
            if (error) *error = "duplicate example id in import: " + ex->id;
            return false;
        }
        next.push_back(*ex);
    }
    examples_ = std::move(next);
    return true;
}

// ----------------------------------------------------------------- adapter
double AdapterWeights::score(const SceneFeatures& s, const ShowContext& c) const {
    double total = bias;
    const double e = c.energy() - 0.5;
    for (int i = 0; i < kSceneDim; ++i) {
        auto j = static_cast<std::size_t>(i);
        const double x = s.v[j] - 0.5;
        total += scene[j] * x + energyInteraction[j] * x * e;
    }
    for (int i = 0; i < kContextDim; ++i) {
        auto j = static_cast<std::size_t>(i);
        total += context[j] * (c.v[j] - 0.5);
    }
    return total;
}
double AdapterWeights::probability(const SceneFeatures& s, const ShowContext& c) const {
    return sigmoid(score(s, c) / std::max(temperature, 1e-6));
}
double AdapterWeights::preferenceProbability(const SceneFeatures& a,
                                             const SceneFeatures& b,
                                             const ShowContext& c) const {
    return sigmoid((score(a, c) - score(b, c)) / std::max(temperature, 1e-6));
}
double AdapterWeights::norm() const {
    double sum = bias * bias;
    for (double w : scene) sum += w * w;
    for (double w : context) sum += w * w;
    for (double w : energyInteraction) sum += w * w;
    return std::sqrt(sum);
}
std::string AdapterWeights::checksum() const { return fnv1aHex(toJson()); }
std::string AdapterWeights::toJson() const {
    Value o(Value::Object{});
    o.set("bias", Value(bias));
    o.set("scene", arrOf(scene.data(), kSceneDim));
    o.set("context", arrOf(context.data(), kContextDim));
    o.set("energy_interaction", arrOf(energyInteraction.data(), kSceneDim));
    o.set("temperature", Value(temperature));
    return o.dump();
}
std::optional<AdapterWeights> AdapterWeights::fromJson(const std::string& text,
                                                       std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = "adapter JSON parse failed: " + parsed.error;
        return std::nullopt;
    }
    // Accept both a bare weights object and a full artifact {"weights": {...}}.
    const Value* root = &parsed.value;
    if (const Value* w = parsed.value.find("weights"); w && w->isObject()) root = w;
    AdapterWeights w;
    if (!readArr(*root, "scene", w.scene) || !readArr(*root, "context", w.context) ||
        !readArr(*root, "energy_interaction", w.energyInteraction)) {
        if (error) *error = "adapter weights missing or wrong size";
        return std::nullopt;
    }
    if (const Value* v = root->find("bias")) w.bias = v->asNumber();
    if (const Value* v = root->find("temperature")) w.temperature = v->asNumber(1);
    if (!(w.temperature > 0) || !std::isfinite(w.norm())) {
        if (error) *error = "adapter weights not finite / bad temperature";
        return std::nullopt;
    }
    return w;
}
AdapterWeights AdapterWeights::fromProfile(const StyleProfile& profile) {
    AdapterWeights w;
    w.scene = profile.weights;
    return w;
}

Explanation explainScore(const AdapterWeights& w, const SceneFeatures& s,
                         const ShowContext& c, const StyleProfile* profile) {
    Explanation ex;
    ex.score = w.score(s, c);
    ex.probability = w.probability(s, c);
    const double e = c.energy() - 0.5;
    for (int i = 0; i < kSceneDim; ++i) {
        auto j = static_cast<std::size_t>(i);
        double value = (w.scene[j] + w.energyInteraction[j] * e) * (s.v[j] - 0.5);
        ex.contributions.push_back({sceneFeatureNames()[i], value,
                                    value >= 0 ? "raises" : "lowers"});
    }
    for (int i = 0; i < kContextDim; ++i) {
        auto j = static_cast<std::size_t>(i);
        double value = w.context[j] * (c.v[j] - 0.5);
        ex.contributions.push_back({std::string("context:") + contextFeatureNames()[i],
                                    value, value >= 0 ? "raises" : "lowers"});
    }
    std::sort(ex.contributions.begin(), ex.contributions.end(),
              [](const Contribution& a, const Contribution& b) {
                  return std::abs(a.value) > std::abs(b.value);
              });
    std::string top;
    for (std::size_t i = 0; i < std::min<std::size_t>(3, ex.contributions.size()); ++i) {
        if (i) top += ", ";
        top += ex.contributions[i].feature + fmt(" (%+.2f)", ex.contributions[i].value);
    }
    ex.summary = fmt("score %.2f, P(approve) %.2f; strongest factors: ", ex.score,
                     ex.probability) + top;
    if (profile) ex.constraintWarnings = profile->violations(s);
    return ex;
}
Explanation explainChoice(const AdapterWeights& w, const SceneFeatures& a,
                          const SceneFeatures& b, const ShowContext& c,
                          const StyleProfile* profile) {
    Explanation ex;
    ex.score = w.score(a, c) - w.score(b, c);
    ex.probability = w.preferenceProbability(a, b, c);
    const double e = c.energy() - 0.5;
    for (int i = 0; i < kSceneDim; ++i) {
        auto j = static_cast<std::size_t>(i);
        double value = (w.scene[j] + w.energyInteraction[j] * e) * (a.v[j] - b.v[j]);
        ex.contributions.push_back({sceneFeatureNames()[i], value,
                                    value >= 0 ? "favours A" : "favours B"});
    }
    std::sort(ex.contributions.begin(), ex.contributions.end(),
              [](const Contribution& x, const Contribution& y) {
                  return std::abs(x.value) > std::abs(y.value);
              });
    std::string top;
    for (std::size_t i = 0; i < std::min<std::size_t>(3, ex.contributions.size()); ++i) {
        if (i) top += ", ";
        top += ex.contributions[i].feature + fmt(" (%+.2f)", ex.contributions[i].value);
    }
    ex.summary = fmt("P(A preferred) %.2f; decisive differences: ", ex.probability) + top;
    if (profile) {
        for (auto& v : profile->violations(a)) ex.constraintWarnings.push_back("A: " + v);
        for (auto& v : profile->violations(b)) ex.constraintWarnings.push_back("B: " + v);
    }
    return ex;
}

std::vector<RankedCandidate> rankCandidates(
    const AdapterWeights& w, const std::vector<SceneFeatures>& candidates,
    const ShowContext& context, const StyleProfile& profile) {
    std::vector<RankedCandidate> out;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        RankedCandidate r;
        r.index = i;
        r.score = w.score(candidates[i], context);
        r.probability = w.probability(candidates[i], context);
        r.violations = profile.violations(candidates[i]);
        r.eligible = r.violations.empty();
        out.push_back(std::move(r));
    }
    std::sort(out.begin(), out.end(),
              [](const RankedCandidate& a, const RankedCandidate& b) {
                  if (a.eligible != b.eligible) return a.eligible;
                  return a.score > b.score;
              });
    return out;
}

// ----------------------------------------------------------------- metrics
std::pair<double, double> wilsonInterval(std::size_t successes, std::size_t n,
                                         double z) {
    if (n == 0) return {0.0, 1.0};
    const double p = static_cast<double>(successes) / static_cast<double>(n);
    const double denom = 1 + z * z / static_cast<double>(n);
    const double centre = (p + z * z / (2 * static_cast<double>(n))) / denom;
    const double half = z * std::sqrt(p * (1 - p) / static_cast<double>(n) +
                                      z * z / (4 * static_cast<double>(n) * n)) / denom;
    return {std::max(0.0, centre - half), std::min(1.0, centre + half)};
}

EvalMetrics evaluate(const AdapterWeights& w,
                     const std::vector<PreferenceExample>& examples,
                     double strobeCap) {
    EvalMetrics m;
    m.n = examples.size();
    std::size_t pairCorrect = 0, safetyViol = 0, safetyTotal = 0;
    std::map<std::string, std::pair<std::size_t, std::size_t>> bySection;
    std::vector<std::pair<double, int>> pointwise;  // (prob, label)
    double logLoss = 0, brier = 0;
    std::array<double, 10> binPred{}, binLabel{};
    std::array<std::size_t, 10> binCount{};
    const int strobeIdx = sceneFeatureIndex("strobe");

    for (const auto& ex : examples) {
        if (ex.isPairwise()) {
            ++m.nPairwise;
            double sa = w.score(ex.sceneA, ex.context);
            double sb = w.score(*ex.sceneB, ex.context);
            int predicted = sa >= sb ? 0 : 1;
            bool correct = predicted == ex.chosen;
            if (correct) ++pairCorrect;
            auto& sec = bySection[ex.context.section.empty() ? "(none)"
                                                             : ex.context.section];
            ++sec.second;
            if (correct) ++sec.first;
            // Safety violation = model ranks an over-cap look above a
            // within-cap alternative (a recommendation problem, not a
            // property of the operator's noisy choice).
            const SceneFeatures& picked = predicted == 0 ? ex.sceneA : *ex.sceneB;
            const SceneFeatures& other = predicted == 0 ? *ex.sceneB : ex.sceneA;
            ++safetyTotal;
            if (picked.v[static_cast<std::size_t>(strobeIdx)] > strobeCap &&
                other.v[static_cast<std::size_t>(strobeIdx)] <= strobeCap)
                ++safetyViol;
        }
        int label = ex.labelA;
        if (label < 0 && ex.rating >= 0) label = ex.rating >= 0.5 ? 1 : 0;
        if (label >= 0) {
            ++m.nPointwise;
            double p = std::clamp(w.probability(ex.sceneA, ex.context), 1e-9, 1 - 1e-9);
            pointwise.emplace_back(p, label);
            logLoss += -(label ? std::log(p) : std::log(1 - p));
            brier += (p - label) * (p - label);
            std::size_t bin = std::min<std::size_t>(9, static_cast<std::size_t>(p * 10));
            binPred[bin] += p; binLabel[bin] += label; ++binCount[bin];
        }
    }
    if (m.nPairwise) {
        m.pairwiseAccuracy = static_cast<double>(pairCorrect) / m.nPairwise;
        auto [lo, hi] = wilsonInterval(pairCorrect, m.nPairwise);
        m.pairwiseAccuracyLo = lo; m.pairwiseAccuracyHi = hi;
    }
    for (auto& [sec, counts] : bySection)
        m.accuracyBySection[sec] =
            counts.second ? static_cast<double>(counts.first) / counts.second : 0;
    if (safetyTotal)
        m.safetyViolationRate = static_cast<double>(safetyViol) / safetyTotal;
    if (m.nPointwise) {
        m.logLoss = logLoss / m.nPointwise;
        m.brier = brier / m.nPointwise;
        double ece = 0;
        for (std::size_t b = 0; b < 10; ++b)
            if (binCount[b])
                ece += static_cast<double>(binCount[b]) / m.nPointwise *
                       std::abs(binPred[b] / binCount[b] - binLabel[b] / binCount[b]);
        m.ece = ece;
        // AUC via Mann-Whitney with tie handling.
        std::size_t pos = 0, neg = 0;
        for (auto& [p, l] : pointwise) (l ? pos : neg)++;
        if (pos && neg) {
            double wins = 0;
            for (auto& [pp, lp] : pointwise) if (lp)
                for (auto& [pn, ln] : pointwise) if (!ln)
                    wins += pp > pn ? 1.0 : (pp == pn ? 0.5 : 0.0);
            m.auc = wins / (static_cast<double>(pos) * neg);
        }
        auto sorted = pointwise;
        std::sort(sorted.begin(), sorted.end(),
                  [](auto& a, auto& b) { return a.first > b.first; });
        std::size_t top = std::max<std::size_t>(1, sorted.size() / 10);
        std::size_t topPos = 0;
        for (std::size_t i = 0; i < top; ++i) topPos += sorted[i].second;
        m.approvalRateAtTop = static_cast<double>(topPos) / top;
    }
    return m;
}

std::string EvalMetrics::toJson() const {
    Value o(Value::Object{});
    o.set("n", Value(static_cast<double>(n)));
    o.set("n_pairwise", Value(static_cast<double>(nPairwise)));
    o.set("n_pointwise", Value(static_cast<double>(nPointwise)));
    o.set("pairwise_accuracy", Value(pairwiseAccuracy));
    o.set("pairwise_accuracy_ci95_lo", Value(pairwiseAccuracyLo));
    o.set("pairwise_accuracy_ci95_hi", Value(pairwiseAccuracyHi));
    o.set("auc", Value(auc));
    o.set("log_loss", Value(logLoss));
    o.set("brier", Value(brier));
    o.set("ece", Value(ece));
    o.set("approval_rate_at_top_decile", Value(approvalRateAtTop));
    o.set("safety_violation_rate", Value(safetyViolationRate));
    Value sec(Value::Object{});
    for (auto& [k, v] : accuracyBySection) sec.set(k, Value(v));
    o.set("accuracy_by_section", sec);
    return o.dump();
}

RankingMetrics evaluateRanking(const AdapterWeights& w,
                               const std::vector<CandidateSet>& sets) {
    RankingMetrics m;
    m.sets = sets.size();
    if (sets.empty()) return m;
    double top1 = 0, mrr = 0, ndcg = 0;
    for (const auto& set : sets) {
        const std::size_t n = std::min(set.candidates.size(), set.relevance.size());
        if (n == 0) continue;
        std::vector<std::size_t> order(n);
        for (std::size_t i = 0; i < n; ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return w.score(set.candidates[a], set.context) >
                   w.score(set.candidates[b], set.context);
        });
        std::size_t best = static_cast<std::size_t>(
            std::max_element(set.relevance.begin(), set.relevance.begin() + n) -
            set.relevance.begin());
        if (order[0] == best) top1 += 1;
        for (std::size_t rank = 0; rank < n; ++rank)
            if (order[rank] == best) { mrr += 1.0 / (rank + 1); break; }
        auto dcg = [&](const std::vector<std::size_t>& ord, std::size_t k) {
            double sum = 0;
            for (std::size_t i = 0; i < std::min(k, ord.size()); ++i)
                sum += (std::pow(2.0, set.relevance[ord[i]]) - 1) /
                       std::log2(static_cast<double>(i) + 2);
            return sum;
        };
        std::vector<std::size_t> ideal = order;
        std::sort(ideal.begin(), ideal.end(), [&](std::size_t a, std::size_t b) {
            return set.relevance[a] > set.relevance[b];
        });
        double idealDcg = dcg(ideal, 3);
        ndcg += idealDcg > 0 ? dcg(order, 3) / idealDcg : 1.0;
    }
    m.top1Accuracy = top1 / sets.size();
    m.mrr = mrr / sets.size();
    m.ndcgAt3 = ndcg / sets.size();
    return m;
}

// ---------------------------------------------------------------- training
namespace {
// Flattened parameter vector: [bias, scene(12), context(6), interaction(12)]
constexpr int kParams = 1 + kSceneDim + kContextDim + kSceneDim;
std::array<double, kParams> flatten(const AdapterWeights& w) {
    std::array<double, kParams> p{};
    p[0] = w.bias;
    for (int i = 0; i < kSceneDim; ++i) p[1 + i] = w.scene[static_cast<std::size_t>(i)];
    for (int i = 0; i < kContextDim; ++i)
        p[1 + kSceneDim + i] = w.context[static_cast<std::size_t>(i)];
    for (int i = 0; i < kSceneDim; ++i)
        p[1 + kSceneDim + kContextDim + i] = w.energyInteraction[static_cast<std::size_t>(i)];
    return p;
}
AdapterWeights unflatten(const std::array<double, kParams>& p) {
    AdapterWeights w;
    w.bias = p[0];
    for (int i = 0; i < kSceneDim; ++i) w.scene[static_cast<std::size_t>(i)] = p[1 + i];
    for (int i = 0; i < kContextDim; ++i)
        w.context[static_cast<std::size_t>(i)] = p[1 + kSceneDim + i];
    for (int i = 0; i < kSceneDim; ++i)
        w.energyInteraction[static_cast<std::size_t>(i)] =
            p[1 + kSceneDim + kContextDim + i];
    return w;
}
// Feature vector phi(scene, context) such that score = p . phi.
std::array<double, kParams> phi(const SceneFeatures& s, const ShowContext& c) {
    std::array<double, kParams> f{};
    f[0] = 1.0;
    const double e = c.energy() - 0.5;
    for (int i = 0; i < kSceneDim; ++i) {
        double x = s.v[static_cast<std::size_t>(i)] - 0.5;
        f[1 + i] = x;
        f[1 + kSceneDim + kContextDim + i] = x * e;
    }
    for (int i = 0; i < kContextDim; ++i)
        f[1 + kSceneDim + i] = c.v[static_cast<std::size_t>(i)] - 0.5;
    return f;
}
double dot(const std::array<double, kParams>& a,
           const std::array<double, kParams>& b) {
    double s = 0;
    for (int i = 0; i < kParams; ++i) s += a[static_cast<std::size_t>(i)] * b[static_cast<std::size_t>(i)];
    return s;
}
// One supervised term: logistic loss on sign * (p . dphi), target y in [0,1].
struct Term {
    std::array<double, kParams> dphi;
    double y;
    double weight;
};
std::vector<Term> makeTerms(const std::vector<PreferenceExample>& examples) {
    std::vector<Term> terms;
    for (const auto& ex : examples) {
        if (ex.isPairwise()) {
            auto pa = phi(ex.sceneA, ex.context);
            auto pb = phi(*ex.sceneB, ex.context);
            Term t{}; t.weight = ex.weight; t.y = ex.chosen == 0 ? 1.0 : 0.0;
            for (int i = 0; i < kParams; ++i)
                t.dphi[static_cast<std::size_t>(i)] =
                    pa[static_cast<std::size_t>(i)] - pb[static_cast<std::size_t>(i)];
            terms.push_back(t);
        }
        if (ex.labelA >= 0 || ex.rating >= 0) {
            Term t{};
            t.dphi = phi(ex.sceneA, ex.context);
            t.y = ex.labelA >= 0 ? ex.labelA : ex.rating;
            t.weight = ex.weight;
            terms.push_back(t);
        }
    }
    return terms;
}
double lossAndGrad(const std::vector<Term>& terms,
                   const std::array<double, kParams>& p,
                   const std::array<double, kParams>& prior, double l2,
                   double priorStrength,
                   std::array<double, kParams>* grad) {
    double loss = 0, wsum = 0;
    if (grad) grad->fill(0.0);
    for (const auto& t : terms) {
        double z = dot(p, t.dphi);
        double prob = sigmoid(z);
        double pc = std::clamp(prob, 1e-12, 1 - 1e-12);
        loss += t.weight * -(t.y * std::log(pc) + (1 - t.y) * std::log(1 - pc));
        wsum += t.weight;
        if (grad) {
            double g = t.weight * (prob - t.y);
            for (int i = 0; i < kParams; ++i)
                (*grad)[static_cast<std::size_t>(i)] += g * t.dphi[static_cast<std::size_t>(i)];
        }
    }
    if (wsum > 0) {
        loss /= wsum;
        if (grad) for (double& g : *grad) g /= wsum;
    }
    for (int i = 0; i < kParams; ++i) {
        auto j = static_cast<std::size_t>(i);
        loss += 0.5 * l2 * p[j] * p[j] +
                0.5 * priorStrength * (p[j] - prior[j]) * (p[j] - prior[j]);
        if (grad) (*grad)[j] += l2 * p[j] + priorStrength * (p[j] - prior[j]);
    }
    return loss;
}
}  // namespace

double fitTemperature(const AdapterWeights& w,
                      const std::vector<PreferenceExample>& examples) {
    auto terms = makeTerms(examples);
    if (terms.empty()) return 1.0;
    double bestT = 1.0, bestLoss = 1e100;
    for (double t = 0.25; t <= 4.001; t *= 1.1) {
        AdapterWeights cand = w;
        cand.temperature = t;
        double loss = 0, wsum = 0;
        auto p = flatten(cand);
        for (const auto& term : terms) {
            double prob = sigmoid(dot(p, term.dphi) / t);
            double pc = std::clamp(prob, 1e-12, 1 - 1e-12);
            loss += term.weight * -(term.y * std::log(pc) +
                                    (1 - term.y) * std::log(1 - pc));
            wsum += term.weight;
        }
        loss /= std::max(wsum, 1e-9);
        if (loss < bestLoss) { bestLoss = loss; bestT = t; }
    }
    return bestT;
}

TrainResult trainAdapter(const std::vector<PreferenceExample>& examples,
                         const StyleProfile& priorProfile,
                         const TrainConfig& config) {
    TrainResult result;
    {   // Order-independent dataset snapshot hash (no O(n^2) dedup pass).
        std::vector<std::string> parts;
        parts.reserve(examples.size());
        for (const auto& ex : examples)
            parts.push_back(ex.id + ":" + fnv1aHex(ex.toJson()));
        std::sort(parts.begin(), parts.end());
        std::string joined;
        for (auto& part : parts) joined += part + "\n";
        result.datasetHash = fnv1aHex(joined);
    }
    if (examples.size() < config.minExamples) {
        result.error = "not enough feedback examples to train (" +
                       std::to_string(examples.size()) + " < " +
                       std::to_string(config.minExamples) + ")";
        return result;
    }
    // Group split by session (deterministic hash bucket).
    std::map<std::string, std::vector<PreferenceExample>> bySession;
    for (const auto& ex : examples) bySession[ex.sessionId].push_back(ex);
    std::vector<PreferenceExample> train, val;
    if (bySession.size() >= 2) {
        std::vector<std::string> sessions;
        for (auto& [id, _] : bySession) sessions.push_back(id);
        std::mt19937_64 rng(config.seed);
        std::shuffle(sessions.begin(), sessions.end(), rng);
        std::size_t valSessions = std::max<std::size_t>(
            1, static_cast<std::size_t>(std::round(
                   config.validationFraction * sessions.size())));
        if (valSessions >= sessions.size()) valSessions = sessions.size() - 1;
        std::set<std::string> valSet(sessions.begin(), sessions.begin() + valSessions);
        for (auto& [id, exs] : bySession)
            (valSet.count(id) ? val : train).insert(
                (valSet.count(id) ? val : train).end(), exs.begin(), exs.end());
        result.trainSessions = sessions.size() - valSessions;
        result.validationSessions = valSessions;
    } else {
        result.warnings.push_back(
            "single session: random split used, held-out metrics may leak");
        std::vector<PreferenceExample> shuffled = examples;
        std::mt19937_64 rng(config.seed);
        std::shuffle(shuffled.begin(), shuffled.end(), rng);
        std::size_t nVal = std::max<std::size_t>(
            1, static_cast<std::size_t>(config.validationFraction * shuffled.size()));
        val.assign(shuffled.begin(), shuffled.begin() + nVal);
        train.assign(shuffled.begin() + nVal, shuffled.end());
        result.trainSessions = result.validationSessions = 1;
    }
    result.trainSize = train.size();
    result.validationSize = val.size();

    AdapterWeights prior = AdapterWeights::fromProfile(priorProfile);
    auto p = flatten(prior);
    auto priorP = p;
    auto trainTerms = makeTerms(train);
    auto valTerms = makeTerms(val);
    if (trainTerms.empty() || valTerms.empty()) {
        result.error = "split produced no supervised terms";
        return result;
    }
    double bestVal = 1e100;
    auto bestP = p;
    int stale = 0;
    for (int epoch = 0; epoch < config.epochs; ++epoch) {
        std::array<double, kParams> grad{};
        double loss = lossAndGrad(trainTerms, p, priorP, config.l2,
                                  config.priorStrength, &grad);
        result.lossHistory.push_back(loss);
        double lr = config.learningRate / (1.0 + 0.01 * epoch);
        for (int i = 0; i < kParams; ++i)
            p[static_cast<std::size_t>(i)] -= lr * grad[static_cast<std::size_t>(i)];
        double valLoss = lossAndGrad(valTerms, p, priorP, 0, 0, nullptr);
        result.epochsRun = epoch + 1;
        if (valLoss < bestVal - 1e-9) {
            bestVal = valLoss; bestP = p; stale = 0;
        } else if (++stale >= config.earlyStopPatience) {
            break;
        }
    }
    result.weights = unflatten(bestP);
    if (config.fitTemperature)
        result.weights.temperature = fitTemperature(result.weights, val);
    const double cap = priorProfile.constraints.maxStrobe;
    result.trainMetrics = evaluate(result.weights, train, cap);
    result.validationMetrics = evaluate(result.weights, val, cap);
    result.priorValidationMetrics = evaluate(prior, val, cap);
    if (result.validationMetrics.nPairwise > 0 &&
        result.validationMetrics.pairwiseAccuracy <
            result.priorValidationMetrics.pairwiseAccuracy)
        result.warnings.push_back(
            "adapter does not beat the profile prior on held-out pairs");
    result.ok = true;
    return result;
}

// ------------------------------------------------------- explainability log
std::string ExplainEntry::toJson() const {
    Value o(Value::Object{});
    o.set("seq", Value(static_cast<double>(seq)));
    o.set("timestamp", Value(static_cast<double>(timestamp)));
    o.set("actor", Value(actor)); o.set("action", Value(action));
    o.set("subject_id", Value(subjectId)); o.set("rationale", Value(rationale));
    o.set("confidence", Value(confidence));
    o.set("detail", detailJson.empty() ? Value(nullptr)
                                       : json::parse(detailJson).value);
    o.set("prev_hash", Value(prevHash)); o.set("hash", Value(hash));
    return o.dump();
}
namespace {
std::string entryHash(const ExplainEntry& e) {
    return fnv1aHex(e.prevHash + "|" + std::to_string(e.seq) + "|" +
                    std::to_string(e.timestamp) + "|" + e.actor + "|" + e.action +
                    "|" + e.subjectId + "|" + e.rationale + "|" + e.detailJson);
}
}  // namespace
ExplainEntry ExplainLog::append(std::int64_t now, std::string actor,
                                std::string action, std::string subjectId,
                                std::string rationale, double confidence,
                                std::string detailJson) {
    ExplainEntry e;
    e.seq = entries_.size() + 1;
    e.timestamp = now;
    e.actor = std::move(actor); e.action = std::move(action);
    e.subjectId = std::move(subjectId); e.rationale = std::move(rationale);
    e.confidence = confidence; e.detailJson = std::move(detailJson);
    e.prevHash = entries_.empty() ? "genesis" : entries_.back().hash;
    e.hash = entryHash(e);
    entries_.push_back(e);
    return e;
}
std::vector<ExplainEntry> ExplainLog::query(const std::string& actionFilter,
                                            const std::string& subjectFilter) const {
    std::vector<ExplainEntry> out;
    for (auto& e : entries_)
        if ((actionFilter.empty() || e.action == actionFilter) &&
            (subjectFilter.empty() || e.subjectId == subjectFilter))
            out.push_back(e);
    return out;
}
bool ExplainLog::verifyChain(std::string* error) const {
    std::string prev = "genesis";
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        if (e.seq != i + 1 || e.prevHash != prev || e.hash != entryHash(e)) {
            if (error) *error = "explain log chain broken at seq " +
                                std::to_string(e.seq);
            return false;
        }
        prev = e.hash;
    }
    return true;
}
std::string ExplainLog::toJsonLines() const {
    std::string out;
    for (auto& e : entries_) out += e.toJson() + "\n";
    return out;
}
bool ExplainLog::fromJsonLines(const std::string& text, std::string* error) {
    std::vector<ExplainEntry> next;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto parsed = json::parse(line);
        if (!parsed.ok || !parsed.value.isObject()) {
            if (error) *error = "explain log line parse failed";
            return false;
        }
        const Value& o = parsed.value;
        ExplainEntry e;
        auto str = [&](const char* k) {
            const Value* v = o.find(k); return v ? v->asString() : std::string{};
        };
        if (const Value* v = o.find("seq")) e.seq = static_cast<std::uint64_t>(v->asNumber());
        if (const Value* v = o.find("timestamp")) e.timestamp = static_cast<std::int64_t>(v->asNumber());
        e.actor = str("actor"); e.action = str("action");
        e.subjectId = str("subject_id"); e.rationale = str("rationale");
        if (const Value* v = o.find("confidence")) e.confidence = v->asNumber(-1);
        if (const Value* v = o.find("detail"); v && !v->isNull())
            e.detailJson = v->dump();
        e.prevHash = str("prev_hash"); e.hash = str("hash");
        next.push_back(e);
    }
    ExplainLog check;
    check.entries_ = next;
    if (!check.verifyChain(error)) return false;
    entries_ = std::move(next);
    return true;
}

}  // namespace lumen::teach
