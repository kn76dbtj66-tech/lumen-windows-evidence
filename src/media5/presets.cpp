// LUMEN media5 — media presets / A-B bus (see header; state model only).
#include "lumen/media5/presets.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace lumen::media5 {
namespace {
double clampd(double v, double lo, double hi) { return std::clamp(v, lo, hi); }
double lerp(double a, double b, double t) { return a + (b - a) * t; }
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
bool containsCi(const std::string& hay, const std::string& needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
// Field access for diff/merge: numeric fields by name.
const std::vector<std::string>& numericFields() {
    static const std::vector<std::string> f = {
        "opacity","speed","scaleX","scaleY","posX","posY","rotationDeg",
        "red","green","blue","effectParam1","effectParam2"};
    return f;
}
double getNum(const LayerSnapshot& l, const std::string& f) {
    if (f == "opacity") return l.opacity;
    if (f == "speed") return l.speed;
    if (f == "scaleX") return l.scaleX;
    if (f == "scaleY") return l.scaleY;
    if (f == "posX") return l.posX;
    if (f == "posY") return l.posY;
    if (f == "rotationDeg") return l.rotationDeg;
    if (f == "red") return l.red;
    if (f == "green") return l.green;
    if (f == "blue") return l.blue;
    if (f == "effectParam1") return l.effectParam1;
    return l.effectParam2;
}
void setNum(LayerSnapshot& l, const std::string& f, double v) {
    if (f == "opacity") l.opacity = v;
    else if (f == "speed") l.speed = v;
    else if (f == "scaleX") l.scaleX = v;
    else if (f == "scaleY") l.scaleY = v;
    else if (f == "posX") l.posX = v;
    else if (f == "posY") l.posY = v;
    else if (f == "rotationDeg") l.rotationDeg = v;
    else if (f == "red") l.red = v;
    else if (f == "green") l.green = v;
    else if (f == "blue") l.blue = v;
    else if (f == "effectParam1") l.effectParam1 = v;
    else l.effectParam2 = v;
}
std::string fmt(double v) {
    std::ostringstream os; os << v; return os.str();
}
} // namespace

std::string toString(Ease5 e) {
    switch (e) {
    case Ease5::Linear: return "linear";
    case Ease5::Smooth: return "smooth";
    case Ease5::EaseIn: return "ease_in";
    case Ease5::EaseOut: return "ease_out";
    case Ease5::Hold: return "hold";
    }
    return "linear";
}
std::optional<Ease5> ease5FromString(const std::string& s) {
    for (auto e : {Ease5::Linear, Ease5::Smooth, Ease5::EaseIn, Ease5::EaseOut,
                   Ease5::Hold})
        if (toString(e) == s) return e;
    return std::nullopt;
}
double applyEase5(Ease5 e, double t) {
    t = clampd(t, 0, 1);
    switch (e) {
    case Ease5::Linear: return t;
    case Ease5::Smooth: return t * t * (3 - 2 * t);
    case Ease5::EaseIn: return t * t;
    case Ease5::EaseOut: return 1 - (1 - t) * (1 - t);
    case Ease5::Hold: return t >= 1 ? 1 : 0;
    }
    return t;
}

std::vector<std::string> LayerSnapshot::validate() const {
    std::vector<std::string> e;
    if (layerId.empty()) e.push_back("layer id is empty");
    if (opacity < 0 || opacity > 1) e.push_back(layerId + ": opacity out of 0..1");
    if (speed < -8 || speed > 8) e.push_back(layerId + ": speed out of -8..8");
    if (scaleX < 0 || scaleY < 0) e.push_back(layerId + ": negative scale");
    for (double c : {red, green, blue})
        if (c < 0 || c > 1) e.push_back(layerId + ": colour out of 0..1");
    if (blend.empty()) e.push_back(layerId + ": blend is empty");
    return e;
}
LayerSnapshot LayerSnapshot::clamped() const {
    LayerSnapshot l = *this;
    l.opacity = clampd(l.opacity, 0, 1);
    l.speed = clampd(l.speed, -8, 8);
    l.scaleX = clampd(l.scaleX, 0, 16); l.scaleY = clampd(l.scaleY, 0, 16);
    l.posX = clampd(l.posX, -2, 2); l.posY = clampd(l.posY, -2, 2);
    l.red = clampd(l.red, 0, 1); l.green = clampd(l.green, 0, 1);
    l.blue = clampd(l.blue, 0, 1);
    l.effectParam1 = clampd(l.effectParam1, 0, 1);
    l.effectParam2 = clampd(l.effectParam2, 0, 1);
    return l;
}
const LayerSnapshot* MediaPreset::layer(const std::string& id) const {
    for (auto& l : layers) if (l.layerId == id) return &l;
    return nullptr;
}
std::vector<std::string> MediaPreset::validate() const {
    std::vector<std::string> e;
    if (id.empty()) e.push_back("preset id is empty");
    if (name.empty()) e.push_back("preset name is empty");
    if (fadeSec < 0 || fadeSec > 120) e.push_back("fadeSec out of 0..120");
    if (energy01 < 0 || energy01 > 1) e.push_back("energy01 out of 0..1");
    std::set<std::string> seen;
    for (auto& l : layers) {
        if (!seen.insert(l.layerId).second)
            e.push_back("duplicate layer id: " + l.layerId);
        for (auto& le : l.validate()) e.push_back(le);
    }
    return e;
}
bool MediaPreset::hasTag(const std::string& tag) const {
    for (auto& t : tags) if (lower(t) == lower(tag)) return true;
    return false;
}

MediaPreset morphPresets(const MediaPreset& a, const MediaPreset& b, double t01,
                         Ease5 ease) {
    double t = applyEase5(ease, t01);
    MediaPreset out = b;
    out.layers.clear();
    std::set<std::string> done;
    for (auto& lb : b.layers) {
        done.insert(lb.layerId);
        const LayerSnapshot* la = a.layer(lb.layerId);
        if (!la) {  // fade in
            LayerSnapshot l = lb; l.opacity = lb.opacity * t;
            out.layers.push_back(l);
            continue;
        }
        LayerSnapshot l = (t >= 0.5 ? lb : *la);  // discrete fields switch
        for (auto& f : numericFields()) setNum(l, f, lerp(getNum(*la, f), getNum(lb, f), t));
        out.layers.push_back(l.clamped());
    }
    for (auto& la : a.layers)
        if (!done.count(la.layerId)) {  // fade out, kept until t reaches 1
            if (t < 1) {
                LayerSnapshot l = la; l.opacity = la.opacity * (1 - t);
                out.layers.push_back(l);
            }
        }
    out.fadeSec = lerp(a.fadeSec, b.fadeSec, t);
    out.energy01 = lerp(a.energy01, b.energy01, t);
    return out;
}

std::vector<PresetDiff> diffPresets(const MediaPreset& a, const MediaPreset& b) {
    std::vector<PresetDiff> out;
    std::set<std::string> ids;
    for (auto& l : a.layers) ids.insert(l.layerId);
    for (auto& l : b.layers) ids.insert(l.layerId);
    for (auto& id : ids) {
        const LayerSnapshot* la = a.layer(id);
        const LayerSnapshot* lb = b.layer(id);
        if (!la) { out.push_back({id, "layer", "", "added"}); continue; }
        if (!lb) { out.push_back({id, "layer", "present", ""}); continue; }
        for (auto& f : numericFields())
            if (std::abs(getNum(*la, f) - getNum(*lb, f)) > 1e-9)
                out.push_back({id, f, fmt(getNum(*la, f)), fmt(getNum(*lb, f))});
        if (la->assetRef != lb->assetRef)
            out.push_back({id, "assetRef", la->assetRef, lb->assetRef});
        if (la->effect != lb->effect)
            out.push_back({id, "effect", std::to_string(la->effect),
                           std::to_string(lb->effect)});
        if (la->blend != lb->blend) out.push_back({id, "blend", la->blend, lb->blend});
        if (la->visible != lb->visible)
            out.push_back({id, "visible", la->visible ? "1" : "0",
                           lb->visible ? "1" : "0"});
        if (la->loop != lb->loop)
            out.push_back({id, "loop", la->loop ? "1" : "0", lb->loop ? "1" : "0"});
    }
    return out;
}

MergeResult mergePresets(const MediaPreset& base, const MediaPreset& ours,
                         const MediaPreset& theirs) {
    MergeResult r;
    r.merged = ours;
    r.merged.layers.clear();
    std::set<std::string> ids;
    for (auto* p : {&base, &ours, &theirs})
        for (auto& l : p->layers) ids.insert(l.layerId);
    for (auto& id : ids) {
        const LayerSnapshot* lb = base.layer(id);
        const LayerSnapshot* lo = ours.layer(id);
        const LayerSnapshot* lt = theirs.layer(id);
        if (!lo && !lt) continue;                    // deleted both / never
        if (!lb) {                                   // added on one/both sides
            if (lo && lt && !(*lo == *lt)) r.conflicts.push_back(id + ".layer");
            r.merged.layers.push_back(lo ? *lo : *lt);
            continue;
        }
        if (!lo || !lt) {                            // deleted on one side
            const LayerSnapshot* kept = lo ? lo : lt;
            if (*kept == *lb) continue;              // clean delete
            r.conflicts.push_back(id + ".layer");    // delete vs modify: keep
            r.merged.layers.push_back(*kept);
            continue;
        }
        LayerSnapshot m = *lo;
        for (auto& f : numericFields()) {
            double bv = getNum(*lb, f), ov = getNum(*lo, f), tv = getNum(*lt, f);
            if (std::abs(ov - bv) < 1e-9) setNum(m, f, tv);
            else if (std::abs(tv - bv) > 1e-9 && std::abs(tv - ov) > 1e-9)
                r.conflicts.push_back(id + "." + f);  // keep ours
        }
        auto mergeStr = [&](const std::string& f, const std::string& bv,
                            const std::string& ov, const std::string& tv,
                            std::string& dst) {
            if (ov == bv) dst = tv;
            else if (tv != bv && tv != ov) r.conflicts.push_back(id + "." + f);
        };
        mergeStr("assetRef", lb->assetRef, lo->assetRef, lt->assetRef, m.assetRef);
        mergeStr("blend", lb->blend, lo->blend, lt->blend, m.blend);
        if (lo->effect == lb->effect) m.effect = lt->effect;
        else if (lt->effect != lb->effect && lt->effect != lo->effect)
            r.conflicts.push_back(id + ".effect");
        if (lo->visible == lb->visible) m.visible = lt->visible;
        if (lo->loop == lb->loop) m.loop = lt->loop;
        r.merged.layers.push_back(m);
    }
    return r;
}

void PresetBank::pushHistory() {
    undo_.push_back(presets_);
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}
bool PresetBank::add(MediaPreset p) {
    if (!p.validate().empty() || find(p.id)) return false;
    pushHistory(); presets_.push_back(std::move(p)); return true;
}
bool PresetBank::update(MediaPreset p) {
    if (!p.validate().empty() || !find(p.id)) return false;
    pushHistory();
    for (auto& x : presets_) if (x.id == p.id) x = p;
    return true;
}
bool PresetBank::remove(const std::string& id) {
    if (!find(id)) return false;
    pushHistory();
    presets_.erase(std::remove_if(presets_.begin(), presets_.end(),
                                   [&](const MediaPreset& p) { return p.id == id; }),
                   presets_.end());
    return true;
}
bool PresetBank::duplicate(const std::string& id, const std::string& newId,
                           const std::string& newName) {
    const MediaPreset* src = find(id);
    if (!src || find(newId) || newId.empty()) return false;
    MediaPreset copy = *src; copy.id = newId;
    if (!newName.empty()) copy.name = newName;
    return add(std::move(copy));
}
const MediaPreset* PresetBank::find(const std::string& id) const {
    for (auto& p : presets_) if (p.id == id) return &p;
    return nullptr;
}
std::vector<MediaPreset> PresetBank::search(const std::string& text) const {
    if (text.empty()) return presets_;
    std::vector<MediaPreset> out;
    for (auto& p : presets_) {
        bool hit = containsCi(p.name, text) || containsCi(p.notes, text) ||
                   containsCi(p.id, text);
        for (auto& t : p.tags) hit = hit || containsCi(t, text);
        for (auto& l : p.layers) hit = hit || containsCi(l.assetRef, text);
        if (hit) out.push_back(p);
    }
    return out;
}
std::vector<MediaPreset> PresetBank::byTag(const std::string& tag) const {
    std::vector<MediaPreset> out;
    for (auto& p : presets_) if (p.hasTag(tag)) out.push_back(p);
    return out;
}
std::vector<std::string> PresetBank::allTags() const {
    std::set<std::string> tags;
    for (auto& p : presets_) for (auto& t : p.tags) tags.insert(lower(t));
    return {tags.begin(), tags.end()};
}
bool PresetBank::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(presets_);
    presets_ = undo_.back(); undo_.pop_back();
    return true;
}
bool PresetBank::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(presets_);
    presets_ = redo_.back(); redo_.pop_back();
    return true;
}
std::string PresetBank::serialize() const {
    std::ostringstream os;
    for (auto& p : presets_) {
        os << "preset " << p.id << ' ' << p.fadeSec << ' ' << p.energy01 << ' ';
        for (std::size_t i = 0; i < p.tags.size(); ++i)
            os << (i ? "," : "") << p.tags[i];
        if (p.tags.empty()) os << '-';
        os << ' ' << p.name << "\n";
        if (!p.notes.empty()) os << "notes " << p.notes << "\n";
        for (auto& l : p.layers)
            os << "layer " << l.layerId << ' ' << (l.assetRef.empty() ? "-" : l.assetRef)
               << ' ' << l.opacity << ' ' << l.speed << ' ' << l.scaleX << ' '
               << l.scaleY << ' ' << l.posX << ' ' << l.posY << ' ' << l.rotationDeg
               << ' ' << l.red << ' ' << l.green << ' ' << l.blue << ' ' << l.effect
               << ' ' << l.effectParam1 << ' ' << l.effectParam2 << ' ' << l.blend
               << ' ' << (l.visible ? 1 : 0) << ' ' << (l.loop ? 1 : 0) << "\n";
    }
    return os.str();
}
std::optional<PresetBank> PresetBank::parse(const std::string& text) {
    PresetBank bank;
    std::optional<MediaPreset> cur;
    auto flush = [&]() {
        if (cur) { if (!bank.add(*cur)) return false; cur.reset(); }
        return true;
    };
    std::istringstream is(text); std::string line;
    while (std::getline(is, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line); std::string tag;
        if (!(ls >> tag)) continue;
        if (tag == "preset") {
            if (!flush()) return std::nullopt;
            MediaPreset p; std::string tags;
            if (!(ls >> p.id >> p.fadeSec >> p.energy01 >> tags))
                return std::nullopt;
            if (tags != "-") {
                std::istringstream ts(tags); std::string t;
                while (std::getline(ts, t, ',')) if (!t.empty()) p.tags.push_back(t);
            }
            std::string rest; std::getline(ls, rest);
            p.name = rest.size() > 1 ? rest.substr(1) : p.id;
            cur = p;
        } else if (tag == "notes" && cur) {
            std::string rest; std::getline(ls, rest);
            cur->notes = rest.size() > 1 ? rest.substr(1) : "";
        } else if (tag == "layer" && cur) {
            LayerSnapshot l; std::string asset; int vis = 1, loop = 1;
            if (!(ls >> l.layerId >> asset >> l.opacity >> l.speed >> l.scaleX
                  >> l.scaleY >> l.posX >> l.posY >> l.rotationDeg >> l.red
                  >> l.green >> l.blue >> l.effect >> l.effectParam1
                  >> l.effectParam2 >> l.blend >> vis >> loop))
                return std::nullopt;
            l.assetRef = asset == "-" ? "" : asset;
            l.visible = vis != 0; l.loop = loop != 0;
            cur->layers.push_back(l);
        } else return std::nullopt;
    }
    if (!flush()) return std::nullopt;
    bank.undo_.clear(); bank.redo_.clear();
    return bank;
}

void ABBus::setCrossfade(double t01) { t_ = clampd(t01, 0, 1); taking_ = false; }
void ABBus::swap() {
    std::swap(a_, b_);
    t_ = 1 - t_;
    taking_ = false;
}
bool ABBus::take(double fadeSec, Ease5 ease) {
    if (!a_ || !b_) return false;
    takeFrom_ = t_;
    takeTo_ = t_ < 0.5 ? 1.0 : 0.0;
    double dur = fadeSec >= 0 ? fadeSec
                              : (takeTo_ > 0.5 ? b_->fadeSec : a_->fadeSec);
    takeDur_ = std::max(0.0, dur);
    takeElapsed_ = 0; ease_ = ease; taking_ = true;
    if (takeDur_ <= 0) { t_ = takeTo_; taking_ = false; }
    return true;
}
void ABBus::tick(double dtSec) {
    if (!taking_ || dtSec <= 0) return;
    takeElapsed_ += dtSec;
    double k = takeDur_ > 0 ? clampd(takeElapsed_ / takeDur_, 0, 1) : 1;
    t_ = lerp(takeFrom_, takeTo_, applyEase5(ease_, k));
    if (k >= 1) { t_ = takeTo_; taking_ = false; }
}
std::optional<MediaPreset> ABBus::output() const {
    if (a_ && b_) return morphPresets(*a_, *b_, t_, Ease5::Linear);
    if (a_) return a_;
    return b_;
}

PresetSuggestion suggestPreset(const PresetBank& bank,
                               const std::vector<std::string>& moodTags,
                               double energy01) {
    PresetSuggestion s;
    double best = -1;
    for (auto& p : bank.all()) {
        double score = 1.0 - std::abs(p.energy01 - clampd(energy01, 0, 1));
        int hits = 0;
        for (auto& t : moodTags) if (p.hasTag(t)) ++hits;
        score += hits * 2.0;
        if (score > best) { best = score; s.preset = p; }
    }
    if (s.preset) {
        s.score = best;
        s.rationale = "best tag/energy match: " + s.preset->name;
    } else s.rationale = "preset bank is empty";
    return s;
}

} // namespace lumen::media5
