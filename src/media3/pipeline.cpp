// LUMEN media3 — pipeline. See pipeline.hpp.
#include "lumen/media3/pipeline.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace lumen::media3 {
namespace {
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
} // namespace

std::pair<std::string, std::string> splitContentRef(const std::string& ref) {
    auto colon = ref.find(':');
    if (colon == std::string::npos) return {"", ref};
    return {lower(ref.substr(0, colon)), ref.substr(colon + 1)};
}
std::optional<ledvideo::Pixel> parseHexColor(const std::string& s) {
    std::string v = s;
    if (!v.empty() && v[0] == '#') v = v.substr(1);
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    if (v.size() == 3) {
        int r = hex(v[0]), g = hex(v[1]), b = hex(v[2]);
        if (r < 0 || g < 0 || b < 0) return std::nullopt;
        return ledvideo::Pixel{std::uint8_t(r * 17), std::uint8_t(g * 17),
                               std::uint8_t(b * 17), 255};
    }
    if (v.size() == 6 || v.size() == 8) {
        std::uint32_t value = 0;
        for (char c : v) {
            int d = hex(c);
            if (d < 0) return std::nullopt;
            value = value * 16 + std::uint32_t(d);
        }
        if (v.size() == 6) value = (value << 8) | 0xff;
        return ledvideo::Pixel::fromPackedRgba(value);
    }
    return std::nullopt;
}

MediaPipeline::MediaPipeline(int width, int height)
    : width_(std::clamp(width, 16, 7680)), height_(std::clamp(height, 16, 4320)),
      server_(width_, height_) {}
bool MediaPipeline::resize(int w, int h) {
    if (w < 16 || h < 16 || w > 7680 || h > 4320) return false;
    width_ = w; height_ = h;
    return server_.resize(w, h);
}
void MediaPipeline::setMask(const std::string& name, MaskStack mask) {
    masks_[name] = std::move(mask);
}
const MaskStack* MediaPipeline::mask(const std::string& name) const {
    auto it = masks_.find(name);
    return it == masks_.end() ? nullptr : &it->second;
}
bool MediaPipeline::setZoneMask(const std::string& zoneId,
                                const std::string& maskName) {
    if (!layout().zone(zoneId)) return false;
    if (maskName.empty()) { zoneMasks_.erase(zoneId); return true; }
    if (!masks_.count(maskName)) return false;
    zoneMasks_[zoneId] = maskName;
    return true;
}
void MediaPipeline::setGrandMaster(double v) {
    grandMaster_ = std::clamp(v, 0.0, 1.0);
    server_.setGrandMaster(grandMaster_);
}

std::optional<ledvideo::Frame> MediaPipeline::resolveContent(
    const std::string& ref, int w, int h, double timeSec,
    std::string* problem) const {
    auto fail = [&](const std::string& why) -> std::optional<ledvideo::Frame> {
        if (problem) *problem = why;
        return std::nullopt;
    };
    if (w <= 0 || h <= 0) return fail("invalid render size");
    if (ref.empty()) return fail("empty content reference");
    auto [scheme, rest] = splitContentRef(ref);
    if (scheme.empty()) scheme = "asset"; // bare id = asset
    if (scheme == "asset") {
        const auto* asset = library().find(rest);
        if (!asset) return fail("unknown asset: " + rest);
        if (asset->missing) return fail("asset missing (relink needed): " + rest);
        // Generative assets render for real; others are media2 slates.
        if (asset->kind == MediaKind::Generative) {
            if (auto gen = genFromString(asset->shaderName)) {
                GenParams params;
                params.base = ShaderParams::deserialize(asset->shaderParams);
                return renderGen(*gen, w, h, timeSec, params);
            }
        }
        auto frame = server_.assetFrame(*asset, std::fmod(
            std::max(0.0, timeSec), std::max(0.001, asset->effectiveDuration())));
        if (frame.width() != w || frame.height() != h)
            frame = frame.scaled(w, h);
        return frame;
    }
    if (scheme == "gen") {
        // gen:<kind>[?palette=Ocean&speed=1.2] — params after '?' as k=v&...
        std::string kindName = rest, query;
        if (auto q = rest.find('?'); q != std::string::npos) {
            kindName = rest.substr(0, q); query = rest.substr(q + 1);
        }
        auto kind = genFromString(kindName);
        if (!kind) return fail("unknown generator: " + kindName);
        GenParams params;
        if (!query.empty()) {
            std::string asParams = query;
            std::replace(asParams.begin(), asParams.end(), '&', ';');
            params = GenParams::deserialize(asParams);
        }
        return renderGen(*kind, w, h, timeSec, params);
    }
    if (scheme == "shader") {
        auto kind = media2::shaderFromString(rest);
        if (!kind) return fail("unknown shader: " + rest);
        return media2::renderShader(*kind, w, h, timeSec, {});
    }
    if (scheme == "graph") {
        auto frame = graph_.render(rest, w, h, timeSec);
        if (!frame.valid()) {
            auto errors = graph_.validate(rest);
            return fail(errors.empty() ? "graph render failed" : errors.front());
        }
        return frame;
    }
    if (scheme == "pattern") {
        for (auto kind : allPatterns())
            if (toString(kind) == lower(rest))
                return renderPattern(kind, w, h, 8, 8);
        return fail("unknown pattern: " + rest);
    }
    if (scheme == "solid") {
        auto color = parseHexColor(rest);
        if (!color) return fail("bad solid colour: " + rest);
        return ledvideo::Frame(w, h, *color);
    }
    if (scheme == "mask") {
        const auto* m = mask(rest);
        if (!m) return fail("unknown mask: " + rest);
        return m->rasterize(w, h);
    }
    if (scheme == "collection") {
        // First asset (sorted) of the collection, recursively.
        auto ids = collections_.assetsRecursive(rest);
        if (ids.empty()) return fail("empty/unknown collection: " + rest);
        return resolveContent("asset:" + *ids.begin(), w, h, timeSec, problem);
    }
    return fail("unknown content scheme: " + scheme);
}

std::vector<ZoneDiagnostics> MediaPipeline::diagnose(double timeSec) const {
    std::vector<ZoneDiagnostics> out;
    for (auto& zone : layout().zones()) {
        ZoneDiagnostics d;
        d.zoneId = zone.id;
        d.contentRef = zone.contentId;
        auto bounds = zone.bounds();
        d.coverageShare = bounds.valid ? bounds.width() * bounds.height() : 0;
        std::string problem;
        auto frame = resolveContent(zone.contentId, 64, 36, timeSec, &problem);
        d.resolved = frame.has_value();
        d.problem = problem;
        if (frame) d.meanLuminance = frame->stats().avgLuminance;
        out.push_back(std::move(d));
    }
    return out;
}

void MediaPipeline::refreshUsage() {
    usage_.clear();
    usage_.indexPlaylists(library());
    for (auto& zone : layout().zones()) {
        auto [scheme, rest] = splitContentRef(zone.contentId);
        if (scheme == "asset" || scheme.empty())
            usage_.add({rest, "zone", zone.id, zone.name});
        else if (scheme == "collection")
            for (auto& id : collections_.assetsRecursive(rest))
                usage_.add({id, "zone", zone.id, zone.name});
    }
}

ledvideo::Frame MediaPipeline::render(double timeSec,
                                      std::vector<std::string>* missingZones) {
    if (blackout_ || grandMaster_ <= 0) {
        ++stats_.framesRendered;
        stats_.zonesRendered = 0;
        stats_.meanLuminance = 0;
        return ledvideo::Frame(width_, height_, {0, 0, 0, 255});
    }
    std::map<std::string, ledvideo::Frame> zoneFrames;
    std::vector<std::string> missing;
    for (auto& zone : layout().zones()) {
        if (!zone.enabled) continue;
        auto bounds = zone.bounds();
        int zw = std::max(8, int(std::lround(
            (bounds.valid ? bounds.width() : 1) * width_)));
        int zh = std::max(8, int(std::lround(
            (bounds.valid ? bounds.height() : 1) * height_)));
        std::string problem;
        auto frame = resolveContent(zone.contentId, zw, zh, timeSec, &problem);
        if (!frame) {
            missing.push_back(zone.id);
            // Magenta slate: missing content is visible, never silent.
            frame = ledvideo::Frame(zw, zh, {255, 0, 255, 255});
        }
        if (auto it = zoneMasks_.find(zone.id); it != zoneMasks_.end())
            if (const auto* m = mask(it->second)) *frame = m->applyTo(*frame);
        zoneFrames[zone.id] = std::move(*frame);
    }
    std::vector<std::string> layoutMissing;
    auto out = layout().render(width_, height_, zoneFrames,
                               {0, 0, 0, 255}, &layoutMissing);
    for (auto& id : layoutMissing)
        if (std::find(missing.begin(), missing.end(), id) == missing.end())
            missing.push_back(id);
    if (grandMaster_ < 1) {
        ledvideo::ColorAdjust adjust;
        adjust.brightness = grandMaster_;
        out.applyColor(adjust);
    }
    ++stats_.framesRendered;
    stats_.zonesRendered = zoneFrames.size() - std::min(zoneFrames.size(),
                                                        missing.size());
    stats_.zonesMissing = missing.size();
    stats_.coverage = layout().coverage();
    stats_.overlap = layout().overlapArea();
    stats_.meanLuminance = out.stats().avgLuminance;
    if (missingZones) *missingZones = missing;
    out.sourceId = "media3-pipeline";
    return out;
}

std::string MediaPipeline::report() const {
    std::ostringstream o;
    o << "LUMEN media3 pipeline " << width_ << "x" << height_
      << " (virtual/demo)\n";
    o << "assets: " << library().size()
      << "  zones: " << layout().zones().size()
      << "  graph nodes: " << graph_.size()
      << "  masks: " << masks_.size() << "\n";
    o << "coverage: " << int(layout().coverage() * 100)
      << "%  overlap: " << int(layout().overlapArea() * 100) << "%\n";
    for (auto& d : diagnose()) {
        o << "zone " << d.zoneId << " <- "
          << (d.contentRef.empty() ? std::string("(none)") : d.contentRef)
          << (d.resolved ? "  ok" : "  MISSING: " + d.problem) << "\n";
    }
    auto issues = auditLibrary(library());
    std::size_t errors = 0, warnings = 0;
    for (auto& i : issues) {
        if (i.severity == Severity::Error) ++errors;
        else if (i.severity == Severity::Warning) ++warnings;
    }
    o << "library audit: " << errors << " errors, " << warnings
      << " warnings, " << issues.size() << " issues total\n";
    return o.str();
}

} // namespace lumen::media3
