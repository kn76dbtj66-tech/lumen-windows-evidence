// LUMEN media2 media-server engine. Virtual frames only; see header.
#include "lumen/media2/server.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace lumen::media2 {
namespace { double clamp01(double v) { return std::clamp(v, 0.0, 1.0); } }

std::string toString(TransportState s) {
    switch (s) { case TransportState::Playing: return "playing";
    case TransportState::Paused: return "paused"; default: return "stopped"; }
}
std::string toString(LoopMode m) {
    switch (m) { case LoopMode::Loop: return "loop";
    case LoopMode::PingPong: return "ping-pong"; default: return "off"; }
}
std::string toString(TransitionKind k) {
    switch (k) { case TransitionKind::Cut: return "cut";
    case TransitionKind::DipToBlack: return "dip-to-black"; default: return "crossfade"; }
}

void Transport::seek(double sec, double duration) {
    positionSec = duration > 0 ? std::clamp(sec, 0.0, duration) : std::max(0.0, sec);
}
bool Transport::advance(double dt, double duration) {
    if (state != TransportState::Playing || dt <= 0) return false;
    double rate = std::clamp(speed, -4.0, 4.0) * direction;
    positionSec += dt * rate;
    if (duration <= 0) { positionSec = std::max(0.0, positionSec); return false; }
    bool wrapped = false;
    if (positionSec >= duration) {
        wrapped = true;
        if (loop == LoopMode::Loop) positionSec = std::fmod(positionSec, duration);
        else if (loop == LoopMode::PingPong) {
            direction = -1;
            positionSec = std::max(0.0, 2 * duration - positionSec);
            if (positionSec > duration) positionSec = duration;
        } else { positionSec = duration; state = TransportState::Paused; }
    } else if (positionSec < 0) {
        wrapped = true;
        if (loop == LoopMode::Loop) positionSec = duration + std::fmod(positionSec, duration);
        else if (loop == LoopMode::PingPong) { direction = 1; positionSec = -positionSec; }
        else { positionSec = 0; state = TransportState::Paused; }
    }
    return wrapped;
}

MediaServer::MediaServer(int width, int height)
    : width_(std::clamp(width, 1, 7680)), height_(std::clamp(height, 1, 4320)) {
    layout_ = presetLayout("full");
}
bool MediaServer::resize(int w, int h) {
    if (w <= 0 || h <= 0 || w > 7680 || h > 4320) return false;
    width_ = w; height_ = h; frozenFrame_.reset();
    return true;
}
bool MediaServer::addLayer(MediaLayer layer, std::string* error) {
    if (layer.id.empty()) { if (error) *error = "empty layer id"; return false; }
    if (this->layer(layer.id)) { if (error) *error = "duplicate layer: " + layer.id; return false; }
    layer.opacity = clamp01(layer.opacity);
    layers_.push_back(std::move(layer));
    return true;
}
bool MediaServer::removeLayer(const std::string& id) {
    auto it = std::remove_if(layers_.begin(), layers_.end(),
        [&](const MediaLayer& l) { return l.id == id && !l.locked; });
    bool removed = it != layers_.end();
    layers_.erase(it, layers_.end());
    return removed;
}
MediaLayer* MediaServer::layer(const std::string& id) {
    for (auto& l : layers_) if (l.id == id) return &l;
    return nullptr;
}
bool MediaServer::moveLayer(const std::string& id, int delta) {
    for (size_t i = 0; i < layers_.size(); ++i) if (layers_[i].id == id) {
        long to = long(i) + delta;
        if (to < 0 || to >= long(layers_.size())) return false;
        std::swap(layers_[i], layers_[size_t(to)]);
        return true;
    }
    return false;
}

ledvideo::Frame MediaServer::assetFrame(const MediaAsset& asset, double positionSec) const {
    if (asset.kind == MediaKind::Generative) {
        auto kind = shaderFromString(asset.shaderName).value_or(ShaderKind::Plasma);
        return renderShader(kind, width_, height_, time_ + positionSec,
                            ShaderParams::deserialize(asset.shaderParams));
    }
    if (asset.kind == MediaKind::SolidColor)
        return ledvideo::Frame(width_, height_, asset.solid);
    // Placeholder slate (NOT decoded media): kind colour field, checker
    // border, moving progress bar, rating pips. Deterministic per asset.
    ledvideo::Pixel base = asset.thumbColor();
    if (asset.missing) base = {200, 0, 200, 255}; // magenta = missing media
    ledvideo::Frame f(width_, height_, base);
    int cell = std::max(4, width_ / 32);
    for (int y = 0; y < height_; ++y) for (int x = 0; x < width_; ++x) {
        bool border = x < cell || y < cell || x >= width_ - cell || y >= height_ - cell;
        if (border && ((x / cell + y / cell) & 1))
            f.set(x, y, {20, 20, 24, 255});
    }
    double dur = asset.effectiveDuration();
    double prog = dur > 0 ? clamp01(positionSec / dur)
                          : std::fmod(time_ * 0.1, 1.0);
    int barY = height_ - std::max(3, height_ / 24);
    for (int y = barY; y < height_; ++y)
        for (int x = 0; x < width_; ++x)
            f.set(x, y, double(x) / width_ <= prog ? ledvideo::Pixel{34, 211, 238, 255}
                                                   : ledvideo::Pixel{30, 32, 40, 255});
    // Diagonal sweep so stills visibly differ from frozen output.
    int sweep = int(std::fmod(time_ * width_ * 0.25, width_ + height_));
    for (int y = 0; y < height_; ++y) {
        int x = sweep - y;
        if (x >= 0 && x < width_) f.set(x, y, {255, 255, 255, 255});
    }
    f.sourceId = "asset:" + asset.id;
    return f;
}

ledvideo::Frame MediaServer::layerFrame(MediaLayer& l, std::vector<std::string>* missing) {
    ledvideo::Frame current;
    if (l.shader) {
        current = renderShader(*l.shader, width_, height_, time_, l.shaderParams);
    } else if (!l.assetId.empty()) {
        if (const MediaAsset* a = library_.find(l.assetId)) {
            current = assetFrame(*a, l.transport.positionSec);
            if (a->missing && missing) missing->push_back(l.id);
        } else {
            current = ledvideo::Frame(width_, height_, {200, 0, 200, 255});
            if (missing) missing->push_back(l.id);
        }
    } else {
        current = ledvideo::Frame(width_, height_, {0, 0, 0, 0});
    }
    if (!l.adjust.isIdentity()) current.applyColor(l.adjust);
    // Transition blend from snapshot.
    if (l.transitionT < 1.0 && l.fadeFrom && l.fadeFrom->valid()) {
        double t = clamp01(l.transitionT);
        if (l.transition == TransitionKind::DipToBlack) {
            if (t < 0.5) {
                ledvideo::Frame black(width_, height_, {0, 0, 0, 255});
                current = crossfadeFrames(*l.fadeFrom, black, t * 2);
            } else {
                ledvideo::Frame black(width_, height_, {0, 0, 0, 255});
                current = crossfadeFrames(black, current, (t - 0.5) * 2);
            }
        } else if (l.transition == TransitionKind::Crossfade) {
            current = crossfadeFrames(*l.fadeFrom, current, t);
        }
    }
    return current;
}

namespace {
void beginTransition(MediaLayer& l, ledvideo::Frame snapshot,
                     TransitionKind tr, double fadeSec) {
    l.transition = tr;
    l.transitionSec = std::max(0.0, fadeSec);
    if (tr == TransitionKind::Cut || fadeSec <= 0) {
        l.transitionT = 1.0; l.fadeFrom.reset();
    } else {
        l.transitionT = 0.0;
        l.fadeFrom = std::move(snapshot);
    }
}
} // namespace

bool MediaServer::assignAsset(const std::string& layerId, const std::string& assetId,
                              TransitionKind tr, double fadeSec) {
    MediaLayer* l = layer(layerId);
    if (!l || l->locked || !library_.find(assetId)) return false;
    beginTransition(*l, layerFrame(*l, nullptr), tr, fadeSec);
    l->assetId = assetId;
    l->shader.reset();
    l->transport.stop();
    l->transport.play();
    library_.recordPlay(assetId);
    return true;
}
bool MediaServer::assignShader(const std::string& layerId, ShaderKind kind,
                               ShaderParams params, TransitionKind tr, double fadeSec) {
    MediaLayer* l = layer(layerId);
    if (!l || l->locked) return false;
    beginTransition(*l, layerFrame(*l, nullptr), tr, fadeSec);
    l->shader = kind;
    l->shaderParams = params.clamped();
    l->assetId.clear();
    l->transport.stop();
    l->transport.play();
    return true;
}
bool MediaServer::clearLayer(const std::string& layerId, double fadeSec) {
    MediaLayer* l = layer(layerId);
    if (!l || l->locked) return false;
    beginTransition(*l, layerFrame(*l, nullptr), TransitionKind::Crossfade, fadeSec);
    l->assetId.clear();
    l->shader.reset();
    l->transport.stop();
    return true;
}

bool MediaServer::addCue(MediaCue cue, std::string* error) {
    if (cue.id.empty()) { if (error) *error = "empty cue id"; return false; }
    for (auto& c : cues_) if (c.id == cue.id) {
        if (error) *error = "duplicate cue: " + cue.id;
        return false;
    }
    cues_.push_back(std::move(cue));
    return true;
}
bool MediaServer::fireCue(const std::string& cueId) {
    for (size_t i = 0; i < cues_.size(); ++i) if (cues_[i].id == cueId) {
        cueIndex_ = int(i);
        cueHoldElapsed_ = 0;
        ++stats_.cuesFired;
        for (auto& a : cues_[i].assignments) {
            MediaLayer* l = layer(a.layerId);
            if (!l) continue;
            l->enabled = a.enabled;
            l->opacity = clamp01(a.opacity);
            if (a.shader) assignShader(a.layerId, *a.shader, a.shaderParams,
                                       cues_[i].transition, cues_[i].fadeSec);
            else if (!a.assetId.empty()) assignAsset(a.layerId, a.assetId,
                                                     cues_[i].transition, cues_[i].fadeSec);
            else clearLayer(a.layerId, cues_[i].fadeSec);
        }
        return true;
    }
    return false;
}
bool MediaServer::fireNextCue() {
    if (cues_.empty()) return false;
    size_t next = cueIndex_ < 0 ? 0 : size_t(cueIndex_ + 1);
    if (next >= cues_.size()) return false;
    return fireCue(cues_[next].id);
}

void MediaServer::tick(double dt) {
    if (dt <= 0) return;
    if (!freeze_) time_ += dt;
    for (auto& l : layers_) {
        double dur = 0;
        if (const MediaAsset* a = library_.find(l.assetId)) dur = a->effectiveDuration();
        if (!freeze_) l.transport.advance(dt, dur);
        if (l.transitionT < 1.0) {
            l.transitionT = l.transitionSec > 0
                ? clamp01(l.transitionT + dt / l.transitionSec) : 1.0;
            if (l.transitionT >= 1.0) { l.fadeFrom.reset(); ++stats_.transitionsDone; }
        }
    }
    // Cue auto-follow.
    if (cueIndex_ >= 0 && cueIndex_ < int(cues_.size())) {
        double hold = cues_[size_t(cueIndex_)].holdSec;
        if (hold > 0) {
            cueHoldElapsed_ += dt;
            if (cueHoldElapsed_ >= hold) fireNextCue();
        }
    }
}

ledvideo::Frame MediaServer::render(std::vector<std::string>* missing) {
    auto t0 = std::chrono::steady_clock::now();
    if (freeze_ && frozenFrame_ && frozenFrame_->valid()) return *frozenFrame_;
    ledvideo::Frame out(width_, height_, {0, 0, 0, 255});
    bool anySolo = false;
    for (auto& l : layers_) if (l.enabled && l.solo) anySolo = true;
    std::size_t active = 0, missingCount = 0;
    if (!blackout_) {
        // Zone-assigned layers composite through the mapping layout;
        // unzoned layers blit full-frame in stack order. To keep a single
        // deterministic order, process layers bottom-to-top, rendering a
        // one-zone layout per zoned layer onto the accumulated output.
        for (auto& l : layers_) {
            if (!l.enabled || l.opacity <= 0) continue;
            if (anySolo && !l.solo) continue;
            if (l.assetId.empty() && !l.shader && l.transitionT >= 1.0) continue;
            ++active;
            std::vector<std::string> layerMissing;
            ledvideo::Frame f = layerFrame(l, &layerMissing);
            missingCount += layerMissing.size();
            if (missing) missing->insert(missing->end(), layerMissing.begin(), layerMissing.end());
            double alpha = clamp01(l.opacity * grandMaster_);
            if (!l.zoneId.empty() && layout_.zone(l.zoneId)) {
                MappingZone z = *layout_.zone(l.zoneId);
                z.opacity = clamp01(z.opacity * alpha);
                for (int y = 0; y < height_; ++y) for (int x = 0; x < width_; ++x) {
                    Point2 pt{(x + 0.5) / width_, (y + 0.5) / height_};
                    double mask = z.maskAt(pt);
                    if (mask <= 0.001) continue;
                    auto uv = z.uvAt(pt);
                    if (!uv) continue;
                    auto px = f.sampleUv(uv->x, uv->y, ledvideo::SampleMode::Bilinear);
                    auto dst = out.at(x, y).value_or(ledvideo::Pixel{});
                    out.set(x, y, ledvideo::Frame::blendPixel(dst, px, mask, l.blend));
                }
            } else {
                out.blit(f, {0, 0, width_, height_}, {}, ledvideo::FitMode::Stretch,
                         alpha, l.blend, ledvideo::SampleMode::Nearest);
            }
        }
    }
    if (grandMaster_ < 1.0 && blackout_) { /* already black */ }
    stats_.layersActive = active;
    stats_.layersMissingContent = missingCount;
    ++stats_.framesRendered;
    stats_.lastRenderMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0).count();
    if (freeze_) frozenFrame_ = out;
    return out;
}

} // namespace lumen::media2
