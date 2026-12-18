// LUMEN media4 — timeline implementation. Demo/virtual only.
#include "lumen/media4/timeline.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>

namespace lumen::media4 {
namespace {
constexpr double kEps = 1e-9;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
std::string esc(const std::string& s) {
    std::string out;
    for (char ch : s) {
        if (ch == '\\') out += "\\\\";
        else if (ch == '|') out += "\\p";
        else if (ch == '\n') out += "\\n";
        else out += ch;
    }
    return out;
}
std::vector<std::string> splitEscaped(const std::string& line) {
    std::vector<std::string> fields;
    std::string cur;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size()) {
            char n = line[++i];
            cur += (n == 'p' ? '|' : n == 'n' ? '\n' : n);
        } else if (line[i] == '|') {
            fields.push_back(cur);
            cur.clear();
        } else cur += line[i];
    }
    fields.push_back(cur);
    return fields;
}
bool overlaps(double a0, double a1, double b0, double b1) {
    return a0 < b1 - kEps && b0 < a1 - kEps;
}
} // namespace

std::string toString(TrackKind k) {
    switch (k) {
    case TrackKind::Video: return "video";
    case TrackKind::Overlay: return "overlay";
    case TrackKind::AudioRef: return "audio";
    case TrackKind::Control: return "control";
    }
    return "video";
}
std::optional<TrackKind> trackKindFromString(const std::string& s) {
    if (s == "video") return TrackKind::Video;
    if (s == "overlay") return TrackKind::Overlay;
    if (s == "audio") return TrackKind::AudioRef;
    if (s == "control") return TrackKind::Control;
    return std::nullopt;
}
std::string toString(MarkerKind k) {
    switch (k) {
    case MarkerKind::Cue: return "cue";
    case MarkerKind::Section: return "section";
    case MarkerKind::Note: return "note";
    case MarkerKind::LoopIn: return "loop-in";
    case MarkerKind::LoopOut: return "loop-out";
    }
    return "cue";
}
std::optional<MarkerKind> markerKindFromString(const std::string& s) {
    if (s == "cue") return MarkerKind::Cue;
    if (s == "section") return MarkerKind::Section;
    if (s == "note") return MarkerKind::Note;
    if (s == "loop-in") return MarkerKind::LoopIn;
    if (s == "loop-out") return MarkerKind::LoopOut;
    return std::nullopt;
}

// ---- Clip -------------------------------------------------------------------
double Clip::sourceTimeAt(double tSec) const {
    double local = std::clamp(tSec - startSec, 0.0, durationSec);
    double src = sourceInSec + local * speed;
    if (sourceDurationSec > 0) {
        if (loop) {
            double span = sourceDurationSec - sourceInSec;
            if (span > kEps && src >= sourceDurationSec)
                src = sourceInSec + std::fmod(src - sourceInSec, span);
        } else {
            src = std::min(src, sourceDurationSec);
        }
    }
    return src;
}
ClipKey Clip::transformAt(double tSec) const {
    ClipKey out;
    out.tSec = std::clamp(tSec - startSec, 0.0, durationSec);
    if (keys.empty()) return out;
    double local = out.tSec;
    if (local <= keys.front().tSec) {
        out = keys.front();
        out.tSec = local;
        return out;
    }
    for (std::size_t i = 0; i + 1 < keys.size(); ++i) {
        const auto& a = keys[i];
        const auto& b = keys[i + 1];
        if (local <= b.tSec) {
            if (a.hold || b.tSec - a.tSec < kEps) {
                out = a;
                out.tSec = local;
                return out;
            }
            double f = (local - a.tSec) / (b.tSec - a.tSec);
            out.opacity = a.opacity + (b.opacity - a.opacity) * f;
            out.scale = a.scale + (b.scale - a.scale) * f;
            out.offsetX = a.offsetX + (b.offsetX - a.offsetX) * f;
            out.offsetY = a.offsetY + (b.offsetY - a.offsetY) * f;
            out.rotationDeg = a.rotationDeg + (b.rotationDeg - a.rotationDeg) * f;
            out.hold = false;
            return out;
        }
    }
    out = keys.back();
    out.tSec = local;
    return out;
}
double Clip::opacityAt(double tSec) const {
    if (!enabled || tSec < startSec || tSec >= endSec()) return 0;
    double local = tSec - startSec;
    double o = clamp01(opacity);
    if (fadeInSec > kEps && local < fadeInSec) o *= local / fadeInSec;
    double remain = durationSec - local;
    if (fadeOutSec > kEps && remain < fadeOutSec) o *= remain / fadeOutSec;
    o *= clamp01(transformAt(tSec).opacity);
    return clamp01(o);
}

// ---- MediaTimeline: helpers -------------------------------------------------
MediaTimeline::Snapshot MediaTimeline::snapshot() const {
    return {tracks_, clips_, markers_, name_};
}
void MediaTimeline::restore(const Snapshot& s) {
    tracks_ = s.tracks;
    clips_ = s.clips;
    markers_ = s.markers;
    name_ = s.name;
}
void MediaTimeline::pushUndo() {
    undo_.push_back(snapshot());
    if (undoLimit_ > 0 && undo_.size() > undoLimit_)
        undo_.erase(undo_.begin(), undo_.begin() +
                        static_cast<std::ptrdiff_t>(undo_.size() - undoLimit_));
    redo_.clear();
}
bool MediaTimeline::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshot());
    restore(undo_.back());
    undo_.pop_back();
    return true;
}
bool MediaTimeline::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshot());
    restore(redo_.back());
    redo_.pop_back();
    return true;
}
Clip* MediaTimeline::mutableClip(const std::string& id) {
    for (auto& c : clips_) if (c.id == id) return &c;
    return nullptr;
}
const Clip* MediaTimeline::clip(const std::string& id) const {
    for (const auto& c : clips_) if (c.id == id) return &c;
    return nullptr;
}
const Track* MediaTimeline::track(const std::string& id) const {
    for (const auto& t : tracks_) if (t.id == id) return &t;
    return nullptr;
}
std::optional<std::size_t> MediaTimeline::trackIndex(const std::string& id) const {
    for (std::size_t i = 0; i < tracks_.size(); ++i)
        if (tracks_[i].id == id) return i;
    return std::nullopt;
}
bool MediaTimeline::editable(const Clip& c) const {
    const Track* t = track(c.trackId);
    return t && !t->locked;
}
bool MediaTimeline::overlapsOnTrack(const Clip& c,
                                    const std::string& ignoreId) const {
    for (const auto& o : clips_) {
        if (o.id == ignoreId || o.trackId != c.trackId) continue;
        if (overlaps(c.startSec, c.endSec(), o.startSec, o.endSec()))
            return true;
    }
    return false;
}
void MediaTimeline::trimNeighboursFor(const Clip& c) {
    std::vector<Clip> kept;
    for (auto o : clips_) {
        if (o.trackId != c.trackId || o.id == c.id ||
            !overlaps(c.startSec, c.endSec(), o.startSec, o.endSec())) {
            kept.push_back(std::move(o));
            continue;
        }
        if (o.startSec < c.startSec - kEps) {           // keep left part
            o.durationSec = c.startSec - o.startSec;
            if (o.durationSec > kEps) kept.push_back(std::move(o));
        } else if (o.endSec() > c.endSec() + kEps) {    // keep right part
            double cut = c.endSec() - o.startSec;
            o.sourceInSec += cut * o.speed;
            o.startSec = c.endSec();
            o.durationSec -= cut;
            if (o.durationSec > kEps) kept.push_back(std::move(o));
        } // fully covered: dropped
    }
    clips_ = std::move(kept);
}

// ---- tracks -----------------------------------------------------------------
bool MediaTimeline::addTrack(Track t, std::string* error) {
    if (t.id.empty()) { if (error) *error = "empty track id"; return false; }
    if (track(t.id)) { if (error) *error = "duplicate track id"; return false; }
    t.opacity = clamp01(t.opacity);
    pushUndo();
    tracks_.push_back(std::move(t));
    return true;
}
bool MediaTimeline::removeTrack(const std::string& id) {
    auto idx = trackIndex(id);
    if (!idx) return false;
    pushUndo();
    clips_.erase(std::remove_if(clips_.begin(), clips_.end(),
                                [&](const Clip& c) { return c.trackId == id; }),
                 clips_.end());
    tracks_.erase(tracks_.begin() + static_cast<std::ptrdiff_t>(*idx));
    return true;
}
bool MediaTimeline::moveTrack(const std::string& id, std::size_t newIndex) {
    auto idx = trackIndex(id);
    if (!idx || newIndex >= tracks_.size()) return false;
    pushUndo();
    Track t = tracks_[*idx];
    tracks_.erase(tracks_.begin() + static_cast<std::ptrdiff_t>(*idx));
    tracks_.insert(tracks_.begin() + static_cast<std::ptrdiff_t>(newIndex),
                   std::move(t));
    return true;
}

// ---- clips ------------------------------------------------------------------
bool MediaTimeline::addClip(Clip c, OverlapPolicy policy, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (c.id.empty()) return fail("empty clip id");
    if (clip(c.id)) return fail("duplicate clip id");
    const Track* t = track(c.trackId);
    if (!t) return fail("unknown track");
    if (t->locked) return fail("track locked");
    if (c.durationSec <= kEps) return fail("duration must be > 0");
    if (c.startSec < 0) return fail("start must be >= 0");
    if (c.speed <= kEps) return fail("speed must be > 0");
    if (policy == OverlapPolicy::Reject && overlapsOnTrack(c, ""))
        return fail("overlaps existing clip");
    c.opacity = clamp01(c.opacity);
    c.fadeInSec = std::clamp(c.fadeInSec, 0.0, c.durationSec);
    c.fadeOutSec = std::clamp(c.fadeOutSec, 0.0, c.durationSec);
    std::sort(c.keys.begin(), c.keys.end(),
              [](const ClipKey& a, const ClipKey& b) { return a.tSec < b.tSec; });
    pushUndo();
    if (policy == OverlapPolicy::TrimExisting) trimNeighboursFor(c);
    clips_.push_back(std::move(c));
    return true;
}
bool MediaTimeline::removeClip(const std::string& id) {
    const Clip* c = clip(id);
    if (!c || !editable(*c)) return false;
    pushUndo();
    clips_.erase(std::remove_if(clips_.begin(), clips_.end(),
                                [&](const Clip& x) { return x.id == id; }),
                 clips_.end());
    return true;
}
bool MediaTimeline::rippleDelete(const std::string& id) {
    const Clip* c = clip(id);
    if (!c || !editable(*c)) return false;
    std::string trackId = c->trackId;
    double end = c->endSec(), dur = c->durationSec;
    pushUndo();
    clips_.erase(std::remove_if(clips_.begin(), clips_.end(),
                                [&](const Clip& x) { return x.id == id; }),
                 clips_.end());
    for (auto& x : clips_)
        if (x.trackId == trackId && x.startSec >= end - kEps)
            x.startSec -= dur;
    return true;
}
std::vector<const Clip*> MediaTimeline::clipsOnTrack(const std::string& id) const {
    std::vector<const Clip*> out;
    for (const auto& c : clips_) if (c.trackId == id) out.push_back(&c);
    std::sort(out.begin(), out.end(),
              [](const Clip* a, const Clip* b) { return a->startSec < b->startSec; });
    return out;
}
std::vector<const Clip*> MediaTimeline::clipsAt(double tSec) const {
    std::vector<const Clip*> out;
    for (const auto& c : clips_)
        if (tSec >= c.startSec && tSec < c.endSec()) out.push_back(&c);
    return out;
}
bool MediaTimeline::moveClip(const std::string& id, double newStartSec,
                             OverlapPolicy policy) {
    const Clip* c = clip(id);
    if (!c || !editable(*c) || newStartSec < 0) return false;
    Clip moved = *c;
    moved.startSec = newStartSec;
    if (policy == OverlapPolicy::Reject && overlapsOnTrack(moved, id))
        return false;
    pushUndo();
    if (policy == OverlapPolicy::TrimExisting) trimNeighboursFor(moved);
    mutableClip(id)->startSec = newStartSec;
    return true;
}
bool MediaTimeline::moveClipToTrack(const std::string& id,
                                    const std::string& trackId,
                                    double newStartSec, OverlapPolicy policy) {
    const Clip* c = clip(id);
    const Track* dst = track(trackId);
    if (!c || !dst || dst->locked || !editable(*c) || newStartSec < 0)
        return false;
    Clip moved = *c;
    moved.trackId = trackId;
    moved.startSec = newStartSec;
    if (policy == OverlapPolicy::Reject && overlapsOnTrack(moved, id))
        return false;
    pushUndo();
    if (policy == OverlapPolicy::TrimExisting) trimNeighboursFor(moved);
    Clip* m = mutableClip(id);
    m->trackId = trackId;
    m->startSec = newStartSec;
    return true;
}
bool MediaTimeline::trimHead(const std::string& id, double deltaSec, bool ripple) {
    const Clip* c = clip(id);
    if (!c || !editable(*c)) return false;
    double d = deltaSec;
    if (d > 0 && d >= c->durationSec - kEps) return false; // would vanish
    if (d < 0) { // extending head needs source + timeline room
        if (c->startSec + d < -kEps) return false;
        if (c->sourceInSec + d * c->speed < -kEps) return false;
        Clip probe = *c;
        probe.startSec += d;
        probe.durationSec -= d;
        if (overlapsOnTrack(probe, id)) return false;
    }
    pushUndo();
    Clip* m = mutableClip(id);
    std::string trackId = m->trackId;
    double oldEnd = m->endSec();
    m->startSec += d;
    m->durationSec -= d;
    m->sourceInSec += d * m->speed;
    for (auto& k : m->keys) k.tSec -= d;
    m->keys.erase(std::remove_if(m->keys.begin(), m->keys.end(),
                                 [&](const ClipKey& k) {
                                     return k.tSec < -kEps ||
                                            k.tSec > m->durationSec + kEps;
                                 }),
                  m->keys.end());
    if (ripple)
        for (auto& x : clips_)
            if (x.id != id && x.trackId == trackId &&
                x.startSec >= oldEnd - kEps)
                x.startSec -= d;
    return true;
}
bool MediaTimeline::trimTail(const std::string& id, double deltaSec, bool ripple) {
    const Clip* c = clip(id);
    if (!c || !editable(*c)) return false;
    double d = deltaSec;
    if (d > 0 && d >= c->durationSec - kEps) return false;
    if (d < 0 && !c->loop && c->sourceDurationSec > 0) {
        double need = c->sourceInSec + (c->durationSec - d) * c->speed;
        if (need > c->sourceDurationSec + kEps) return false;
    }
    Clip probe = *c;
    probe.durationSec -= d;
    if (d < 0 && overlapsOnTrack(probe, id)) return false;
    pushUndo();
    Clip* m = mutableClip(id);
    std::string trackId = m->trackId;
    double oldEnd = m->endSec();
    m->durationSec -= d;
    m->keys.erase(std::remove_if(m->keys.begin(), m->keys.end(),
                                 [&](const ClipKey& k) {
                                     return k.tSec > m->durationSec + kEps;
                                 }),
                  m->keys.end());
    if (ripple)
        for (auto& x : clips_)
            if (x.id != id && x.trackId == trackId &&
                x.startSec >= oldEnd - kEps)
                x.startSec -= d;
    return true;
}
bool MediaTimeline::splitClip(const std::string& id, double tSec,
                              const std::string& newId) {
    const Clip* c = clip(id);
    if (!c || !editable(*c) || clip(newId) || newId.empty()) return false;
    if (tSec <= c->startSec + kEps || tSec >= c->endSec() - kEps) return false;
    pushUndo();
    Clip right = *mutableClip(id);
    double local = tSec - right.startSec;
    right.id = newId;
    right.startSec = tSec;
    right.durationSec -= local;
    right.sourceInSec += local * right.speed;
    right.fadeInSec = 0;
    right.keys.clear();
    for (const auto& k : mutableClip(id)->keys)
        if (k.tSec > local + kEps) {
            ClipKey nk = k;
            nk.tSec -= local;
            right.keys.push_back(nk);
        }
    Clip* left = mutableClip(id);
    left->durationSec = local;
    left->fadeOutSec = 0;
    left->keys.erase(std::remove_if(left->keys.begin(), left->keys.end(),
                                    [&](const ClipKey& k) {
                                        return k.tSec > local + kEps;
                                    }),
                     left->keys.end());
    clips_.push_back(std::move(right));
    return true;
}
bool MediaTimeline::slipClip(const std::string& id, double deltaSec) {
    const Clip* c = clip(id);
    if (!c || !editable(*c)) return false;
    double newIn = c->sourceInSec + deltaSec;
    if (newIn < -kEps) return false;
    if (!c->loop && c->sourceDurationSec > 0 &&
        newIn + c->durationSec * c->speed > c->sourceDurationSec + kEps)
        return false;
    pushUndo();
    mutableClip(id)->sourceInSec = std::max(0.0, newIn);
    return true;
}
bool MediaTimeline::slideClip(const std::string& id, double deltaSec) {
    const Clip* c = clip(id);
    if (!c || !editable(*c) || c->startSec + deltaSec < 0) return false;
    // Find butt-joined neighbours.
    Clip *prev = nullptr, *next = nullptr;
    for (auto& x : clips_) {
        if (x.id == id || x.trackId != c->trackId) continue;
        if (std::abs(x.endSec() - c->startSec) < 1e-6) prev = &x;
        if (std::abs(x.startSec - c->endSec()) < 1e-6) next = &x;
    }
    if (deltaSec > 0) {
        if (prev && prev->durationSec + deltaSec <= kEps) return false;
        if (next && next->durationSec - deltaSec <= kEps) return false;
        if (!next) { // must not collide with anything ahead
            Clip probe = *c;
            probe.startSec += deltaSec;
            if (overlapsOnTrack(probe, id)) return false;
        }
    } else if (deltaSec < 0) {
        if (prev && prev->durationSec + deltaSec <= kEps) return false;
        if (next && next->durationSec - deltaSec <= kEps) return false;
        if (!prev) {
            Clip probe = *c;
            probe.startSec += deltaSec;
            if (overlapsOnTrack(probe, id)) return false;
        }
    } else return true;
    pushUndo();
    // Re-find after pushUndo (pointers into clips_ stay valid: no realloc of
    // clips_ itself, snapshots copy). prev/next still point into clips_.
    if (prev) prev->durationSec += deltaSec;
    if (next) {
        next->startSec += deltaSec;
        next->durationSec -= deltaSec;
        next->sourceInSec += deltaSec * next->speed;
    }
    mutableClip(id)->startSec += deltaSec;
    return true;
}
bool MediaTimeline::rollEdit(const std::string& leftId,
                             const std::string& rightId, double deltaSec) {
    const Clip* l = clip(leftId);
    const Clip* r = clip(rightId);
    if (!l || !r || l->trackId != r->trackId) return false;
    if (!editable(*l) || !editable(*r)) return false;
    if (std::abs(l->endSec() - r->startSec) > 1e-6) return false;
    if (l->durationSec + deltaSec <= kEps) return false;
    if (r->durationSec - deltaSec <= kEps) return false;
    if (r->sourceInSec + deltaSec * r->speed < -kEps) return false;
    if (!l->loop && l->sourceDurationSec > 0 && deltaSec > 0 &&
        l->sourceInSec + (l->durationSec + deltaSec) * l->speed >
            l->sourceDurationSec + kEps)
        return false;
    pushUndo();
    mutableClip(leftId)->durationSec += deltaSec;
    Clip* rm = mutableClip(rightId);
    rm->startSec += deltaSec;
    rm->durationSec -= deltaSec;
    rm->sourceInSec += deltaSec * rm->speed;
    return true;
}
bool MediaTimeline::duplicateClip(const std::string& id,
                                  const std::string& newId,
                                  double newStartSec, OverlapPolicy policy) {
    const Clip* c = clip(id);
    if (!c) return false;
    Clip copy = *c;
    copy.id = newId;
    copy.startSec = newStartSec;
    return addClip(std::move(copy), policy);
}
bool MediaTimeline::setClipSpeed(const std::string& id, double speed,
                                 bool keepDuration) {
    const Clip* c = clip(id);
    if (!c || !editable(*c) || speed <= kEps) return false;
    double newDur = keepDuration ? c->durationSec
                                 : c->durationSec * c->speed / speed;
    Clip probe = *c;
    probe.durationSec = newDur;
    if (overlapsOnTrack(probe, id)) return false;
    pushUndo();
    Clip* m = mutableClip(id);
    m->speed = speed;
    m->durationSec = newDur;
    return true;
}
bool MediaTimeline::setClipOpacity(const std::string& id, double opacity) {
    const Clip* c = clip(id);
    if (!c || !editable(*c)) return false;
    pushUndo();
    mutableClip(id)->opacity = clamp01(opacity);
    return true;
}
bool MediaTimeline::setClipFades(const std::string& id, double in, double out) {
    const Clip* c = clip(id);
    if (!c || !editable(*c)) return false;
    pushUndo();
    Clip* m = mutableClip(id);
    m->fadeInSec = std::clamp(in, 0.0, m->durationSec);
    m->fadeOutSec = std::clamp(out, 0.0, m->durationSec);
    return true;
}
bool MediaTimeline::setClipEnabled(const std::string& id, bool enabled) {
    const Clip* c = clip(id);
    if (!c || !editable(*c)) return false;
    pushUndo();
    mutableClip(id)->enabled = enabled;
    return true;
}
bool MediaTimeline::addKey(const std::string& clipId, ClipKey key) {
    const Clip* c = clip(clipId);
    if (!c || !editable(*c)) return false;
    if (key.tSec < -kEps || key.tSec > c->durationSec + kEps) return false;
    if (key.scale <= kEps) return false;
    key.opacity = clamp01(key.opacity);
    key.offsetX = std::clamp(key.offsetX, -1.0, 1.0);
    key.offsetY = std::clamp(key.offsetY, -1.0, 1.0);
    pushUndo();
    Clip* m = mutableClip(clipId);
    m->keys.erase(std::remove_if(m->keys.begin(), m->keys.end(),
                                 [&](const ClipKey& k) {
                                     return std::abs(k.tSec - key.tSec) < 1e-6;
                                 }),
                  m->keys.end());
    m->keys.push_back(key);
    std::sort(m->keys.begin(), m->keys.end(),
              [](const ClipKey& a, const ClipKey& b) { return a.tSec < b.tSec; });
    return true;
}
bool MediaTimeline::removeKey(const std::string& clipId, double tSec) {
    const Clip* c = clip(clipId);
    if (!c || !editable(*c)) return false;
    bool found = false;
    for (const auto& k : c->keys)
        if (std::abs(k.tSec - tSec) < 1e-6) found = true;
    if (!found) return false;
    pushUndo();
    Clip* m = mutableClip(clipId);
    m->keys.erase(std::remove_if(m->keys.begin(), m->keys.end(),
                                 [&](const ClipKey& k) {
                                     return std::abs(k.tSec - tSec) < 1e-6;
                                 }),
                  m->keys.end());
    return true;
}

// ---- markers ----------------------------------------------------------------
bool MediaTimeline::addMarker(Marker m, std::string* error) {
    if (m.id.empty() || m.tSec < 0) {
        if (error) *error = "bad marker";
        return false;
    }
    for (const auto& x : markers_)
        if (x.id == m.id) {
            if (error) *error = "duplicate marker id";
            return false;
        }
    pushUndo();
    markers_.push_back(std::move(m));
    std::sort(markers_.begin(), markers_.end(),
              [](const Marker& a, const Marker& b) { return a.tSec < b.tSec; });
    return true;
}
bool MediaTimeline::removeMarker(const std::string& id) {
    bool found = false;
    for (const auto& m : markers_) if (m.id == id) found = true;
    if (!found) return false;
    pushUndo();
    markers_.erase(std::remove_if(markers_.begin(), markers_.end(),
                                  [&](const Marker& m) { return m.id == id; }),
                   markers_.end());
    return true;
}
std::vector<Marker> MediaTimeline::markersInRange(double t0, double t1) const {
    std::vector<Marker> out;
    for (const auto& m : markers_)
        if (m.tSec >= t0 && m.tSec <= t1) out.push_back(m);
    return out;
}
std::optional<Marker> MediaTimeline::nextMarker(double tSec) const {
    for (const auto& m : markers_)
        if (m.tSec > tSec + kEps) return m;
    return std::nullopt;
}
std::optional<Marker> MediaTimeline::nextMarker(double tSec,
                                                MarkerKind kind) const {
    for (const auto& m : markers_)
        if (m.kind == kind && m.tSec > tSec + kEps) return m;
    return std::nullopt;
}
std::optional<std::pair<double, double>> MediaTimeline::loopRegion() const {
    std::optional<double> in, out;
    for (const auto& m : markers_) {
        if (m.kind == MarkerKind::LoopIn && !in) in = m.tSec;
        if (m.kind == MarkerKind::LoopOut && !out) out = m.tSec;
    }
    if (in && out && *out > *in) return std::pair{*in, *out};
    return std::nullopt;
}

// ---- queries ----------------------------------------------------------------
double MediaTimeline::durationSec() const {
    double d = 0;
    for (const auto& c : clips_) d = std::max(d, c.endSec());
    for (const auto& m : markers_) d = std::max(d, m.tSec);
    return d;
}
double MediaTimeline::quantize(double tSec, double fps) {
    if (fps <= kEps) return tSec;
    return std::round(tSec * fps) / fps;
}
double MediaTimeline::snap(double tSec, double thresholdSec,
                           double gridSec) const {
    double best = tSec, bestDist = thresholdSec;
    auto consider = [&](double cand) {
        double d = std::abs(cand - tSec);
        if (d <= bestDist) { bestDist = d; best = cand; }
    };
    for (const auto& c : clips_) { consider(c.startSec); consider(c.endSec()); }
    for (const auto& m : markers_) consider(m.tSec);
    if (gridSec > kEps) consider(std::round(tSec / gridSec) * gridSec);
    return best;
}
std::vector<std::pair<double, double>>
MediaTimeline::gapsOnTrack(const std::string& trackId) const {
    auto cs = clipsOnTrack(trackId);
    std::vector<std::pair<double, double>> gaps;
    double cursor = -1;
    for (const Clip* c : cs) {
        if (cursor >= 0 && c->startSec > cursor + kEps)
            gaps.emplace_back(cursor, c->startSec);
        cursor = std::max(cursor, c->endSec());
    }
    return gaps;
}
std::vector<TimelineIssue> MediaTimeline::validate() const {
    std::vector<TimelineIssue> out;
    std::set<std::string> usedTracks;
    for (const auto& c : clips_) {
        usedTracks.insert(c.trackId);
        if (!track(c.trackId))
            out.push_back({"unknown-track", c.id, "clip on unknown track", true});
        if (c.assetId.empty())
            out.push_back({"no-asset", c.id, "clip has no asset reference", true});
        if (!c.loop && c.sourceDurationSec > 0 &&
            c.sourceInSec + c.durationSec * c.speed > c.sourceDurationSec + 1e-6)
            out.push_back({"beyond-source", c.id,
                           "clip runs past end of source media", false});
        if (c.fadeInSec + c.fadeOutSec > c.durationSec + kEps)
            out.push_back({"fades-overlap", c.id,
                           "fade in + fade out exceed clip duration", false});
    }
    for (const auto& t : tracks_) {
        auto cs = clipsOnTrack(t.id);
        for (std::size_t i = 0; i + 1 < cs.size(); ++i)
            if (overlaps(cs[i]->startSec, cs[i]->endSec(),
                         cs[i + 1]->startSec, cs[i + 1]->endSec()))
                out.push_back({"overlap", cs[i + 1]->id,
                               "clips overlap on track " + t.id, false});
        for (const auto& g : gapsOnTrack(t.id))
            out.push_back({"gap", "", "gap on track " + t.id + " from " +
                            fmt(g.first) + "s to " + fmt(g.second) + "s", false});
        if (!usedTracks.count(t.id))
            out.push_back({"empty-track", "", "track " + t.id + " is empty", false});
    }
    bool hasIn = false, hasOut = false;
    for (const auto& m : markers_) {
        if (m.kind == MarkerKind::LoopIn) hasIn = true;
        if (m.kind == MarkerKind::LoopOut) hasOut = true;
    }
    if (hasIn != hasOut)
        out.push_back({"loop-unpaired", "", "loop in/out markers unpaired", false});
    return out;
}
TimelineStats MediaTimeline::stats() const {
    TimelineStats s;
    s.tracks = tracks_.size();
    s.clips = clips_.size();
    s.markers = markers_.size();
    s.durationSec = durationSec();
    std::vector<std::pair<double, double>> spans;
    for (const auto& c : clips_)
        if (c.enabled) spans.emplace_back(c.startSec, c.endSec());
    std::sort(spans.begin(), spans.end());
    double cur0 = -1, cur1 = -1;
    for (const auto& sp : spans) {
        if (cur0 < 0) { cur0 = sp.first; cur1 = sp.second; }
        else if (sp.first <= cur1 + kEps) cur1 = std::max(cur1, sp.second);
        else { s.coverageSec += cur1 - cur0; cur0 = sp.first; cur1 = sp.second; }
    }
    if (cur0 >= 0) s.coverageSec += cur1 - cur0;
    for (const auto& issue : validate()) {
        if (issue.code == "overlap") ++s.overlaps;
        if (issue.code == "gap") ++s.gaps;
    }
    return s;
}
std::vector<ActiveClip> MediaTimeline::evaluate(double tSec) const {
    std::vector<ActiveClip> out;
    for (std::size_t ti = 0; ti < tracks_.size(); ++ti) {
        const Track& t = tracks_[ti];
        if (t.hidden) continue;
        std::vector<const Clip*> active;
        for (const auto& c : clips_)
            if (c.trackId == t.id && c.enabled && tSec >= c.startSec &&
                tSec < c.endSec())
                active.push_back(&c);
        std::sort(active.begin(), active.end(),
                  [](const Clip* a, const Clip* b) {
                      return a->startSec < b->startSec;
                  });
        for (const Clip* c : active) {
            ActiveClip a;
            a.clipId = c->id;
            a.assetId = c->assetId;
            a.trackId = t.id;
            a.trackIndex = ti;
            a.localSec = tSec - c->startSec;
            a.sourceSec = c->sourceTimeAt(tSec);
            a.opacity = clamp01(c->opacityAt(tSec) * clamp01(t.opacity));
            a.transform = c->transformAt(tSec);
            a.transform.opacity = a.opacity;
            out.push_back(std::move(a));
        }
    }
    return out;
}
std::string MediaTimeline::explainAt(double tSec) const {
    auto active = evaluate(tSec);
    std::ostringstream os;
    os << "media4 timeline '" << name_ << "' at " << fmt(tSec) << "s: ";
    if (active.empty()) {
        os << "nothing on screen (gap or blackout region)";
    } else {
        os << active.size() << " layer(s) bottom-to-top:";
        for (const auto& a : active)
            os << " [" << a.trackId << "] " << a.assetId << " src "
               << fmt(a.sourceSec) << "s opacity " << fmt(a.opacity) << ";";
    }
    if (auto nm = nextMarker(tSec))
        os << " next marker '" << nm->label << "' at " << fmt(nm->tSec) << "s";
    return os.str();
}
std::vector<std::string> MediaTimeline::suggestFixes() const {
    std::vector<std::string> out;
    for (const auto& i : validate()) {
        if (i.code == "overlap")
            out.push_back("trim or move clip " + i.clipId +
                          " to resolve the overlap, or accept a crossfade");
        else if (i.code == "gap")
            out.push_back("fill the gap (" + i.message +
                          ") with a loop, still or fade to black");
        else if (i.code == "beyond-source")
            out.push_back("enable loop or shorten clip " + i.clipId);
        else if (i.code == "no-asset")
            out.push_back("assign content to clip " + i.clipId);
        else if (i.code == "loop-unpaired")
            out.push_back("add the missing loop marker");
        else if (i.code == "fades-overlap")
            out.push_back("shorten fades on clip " + i.clipId);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

// ---- serialization ----------------------------------------------------------
std::string MediaTimeline::serialize() const {
    std::ostringstream os;
    os << "lumen-media4-timeline|1|" << esc(name_) << "\n";
    for (const auto& t : tracks_)
        os << "track|" << esc(t.id) << '|' << esc(t.name) << '|'
           << toString(t.kind) << '|' << (t.locked ? 1 : 0) << '|'
           << (t.hidden ? 1 : 0) << '|' << fmt(t.opacity) << "\n";
    for (const auto& c : clips_) {
        os << "clip|" << esc(c.id) << '|' << esc(c.assetId) << '|'
           << esc(c.trackId) << '|' << fmt(c.startSec) << '|'
           << fmt(c.durationSec) << '|' << fmt(c.sourceInSec) << '|'
           << fmt(c.sourceDurationSec) << '|' << fmt(c.speed) << '|'
           << (c.loop ? 1 : 0) << '|' << (c.enabled ? 1 : 0) << '|'
           << fmt(c.opacity) << '|' << fmt(c.fadeInSec) << '|'
           << fmt(c.fadeOutSec) << '|' << esc(c.label) << '|'
           << esc(c.colorLabel) << "\n";
        for (const auto& k : c.keys)
            os << "key|" << esc(c.id) << '|' << fmt(k.tSec) << '|'
               << fmt(k.opacity) << '|' << fmt(k.scale) << '|'
               << fmt(k.offsetX) << '|' << fmt(k.offsetY) << '|'
               << fmt(k.rotationDeg) << '|' << (k.hold ? 1 : 0) << "\n";
    }
    for (const auto& m : markers_)
        os << "marker|" << esc(m.id) << '|' << fmt(m.tSec) << '|'
           << esc(m.label) << '|' << toString(m.kind) << '|'
           << esc(m.colorLabel) << "\n";
    return os.str();
}
std::optional<MediaTimeline> MediaTimeline::deserialize(const std::string& text,
                                                        std::string* error) {
    MediaTimeline tl;
    std::istringstream in(text);
    std::string line;
    bool header = false;
    auto num = [](const std::string& s) { return std::stod(s); };
    try {
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            auto f = splitEscaped(line);
            if (f.empty()) continue;
            if (f[0] == "lumen-media4-timeline") {
                if (f.size() < 3 || f[1] != "1") {
                    if (error) *error = "unsupported timeline format";
                    return std::nullopt;
                }
                tl.name_ = f[2];
                header = true;
            } else if (f[0] == "track" && f.size() >= 7) {
                Track t;
                t.id = f[1]; t.name = f[2];
                t.kind = trackKindFromString(f[3]).value_or(TrackKind::Video);
                t.locked = f[4] == "1";
                t.hidden = f[5] == "1";
                t.opacity = num(f[6]);
                if (tl.track(t.id)) { if (error) *error = "duplicate track"; return std::nullopt; }
                tl.tracks_.push_back(std::move(t));
            } else if (f[0] == "clip" && f.size() >= 16) {
                Clip c;
                c.id = f[1]; c.assetId = f[2]; c.trackId = f[3];
                c.startSec = num(f[4]); c.durationSec = num(f[5]);
                c.sourceInSec = num(f[6]); c.sourceDurationSec = num(f[7]);
                c.speed = num(f[8]); c.loop = f[9] == "1";
                c.enabled = f[10] == "1"; c.opacity = num(f[11]);
                c.fadeInSec = num(f[12]); c.fadeOutSec = num(f[13]);
                c.label = f[14]; c.colorLabel = f[15];
                if (c.durationSec <= 0 || c.speed <= 0) {
                    if (error) *error = "bad clip numbers";
                    return std::nullopt;
                }
                tl.clips_.push_back(std::move(c));
            } else if (f[0] == "key" && f.size() >= 9) {
                Clip* c = tl.mutableClip(f[1]);
                if (!c) { if (error) *error = "key for unknown clip"; return std::nullopt; }
                ClipKey k;
                k.tSec = num(f[2]); k.opacity = num(f[3]); k.scale = num(f[4]);
                k.offsetX = num(f[5]); k.offsetY = num(f[6]);
                k.rotationDeg = num(f[7]); k.hold = f[8] == "1";
                c->keys.push_back(k);
            } else if (f[0] == "marker" && f.size() >= 6) {
                Marker m;
                m.id = f[1]; m.tSec = num(f[2]); m.label = f[3];
                m.kind = markerKindFromString(f[4]).value_or(MarkerKind::Cue);
                m.colorLabel = f[5];
                tl.markers_.push_back(std::move(m));
            } else {
                if (error) *error = "unknown line: " + f[0];
                return std::nullopt;
            }
        }
    } catch (...) {
        if (error) *error = "parse error";
        return std::nullopt;
    }
    if (!header) {
        if (error) *error = "missing header";
        return std::nullopt;
    }
    for (auto& c : tl.clips_)
        std::sort(c.keys.begin(), c.keys.end(),
                  [](const ClipKey& a, const ClipKey& b) { return a.tSec < b.tSec; });
    std::sort(tl.markers_.begin(), tl.markers_.end(),
              [](const Marker& a, const Marker& b) { return a.tSec < b.tSec; });
    tl.clearHistory();
    return tl;
}

} // namespace lumen::media4
