#pragma once
// LUMEN media3 — pipeline tying library + generative graph + mapping zones
// together: each media2 mapping zone names its content with a scheme
// (asset:<id>, gen:<kind>, shader:<kind>, graph:<nodeId>, pattern:<kind>,
// solid:#rrggbb, mask:<name>), the pipeline resolves and renders it into
// the virtual output frame with per-zone masks and diagnostics.
// Demo/virtual only: asset frames are deterministic slates (media2 server
// semantics), never decoded media or physical output.
#include "lumen/media3/library.hpp"
#include "lumen/media3/mapping.hpp"
#include "lumen/media3/shaders.hpp"
#include "lumen/media2/server.hpp"
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media3 {

struct ZoneDiagnostics {
    std::string zoneId, contentRef;
    bool resolved = false;
    std::string problem;          // empty when resolved
    double coverageShare = 0;     // zone bounds area / canvas (approx)
    double meanLuminance = 0;     // of the rendered zone frame
};
struct PipelineStats {
    std::uint64_t framesRendered = 0;
    std::size_t zonesRendered = 0, zonesMissing = 0;
    double coverage = 0, overlap = 0;   // from the mapping layout
    double meanLuminance = 0;
};

class MediaPipeline {
public:
    MediaPipeline(int width = 640, int height = 360);
    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    bool resize(int w, int h);

    ContentLibrary& library() { return server_.library(); }
    [[nodiscard]] const ContentLibrary& library() const { return server_.library(); }
    media2::MappingLayout& layout() { return server_.layout(); }
    [[nodiscard]] const media2::MappingLayout& layout() const { return server_.layout(); }
    ShaderGraph& graph() { return graph_; }
    [[nodiscard]] const ShaderGraph& graph() const { return graph_; }
    CollectionTree& collections() { return collections_; }
    UsageIndex& usage() { return usage_; }

    // Named masks usable as zone masks and via mask:<name> content.
    void setMask(const std::string& name, MaskStack mask);
    [[nodiscard]] const MaskStack* mask(const std::string& name) const;
    bool setZoneMask(const std::string& zoneId, const std::string& maskName);

    void setGrandMaster(double v);
    [[nodiscard]] double grandMaster() const { return grandMaster_; }
    void setBlackout(bool b) { blackout_ = b; }
    [[nodiscard]] bool blackout() const { return blackout_; }

    // Resolve one content reference to a frame at zone resolution.
    // Returns nullopt + problem text when unresolvable (never stale).
    std::optional<ledvideo::Frame> resolveContent(const std::string& ref, int w, int h,
                                                  double timeSec,
                                                  std::string* problem = nullptr) const;
    // Content refs referenced by zones but not resolvable, with reasons.
    [[nodiscard]] std::vector<ZoneDiagnostics> diagnose(double timeSec = 0) const;
    // Rebuild usage index from zones + playlists + collections.
    void refreshUsage();

    ledvideo::Frame render(double timeSec,
                           std::vector<std::string>* missingZones = nullptr);
    [[nodiscard]] PipelineStats stats() const { return stats_; }
    // Human-readable show report: zones, coverage, missing, audit summary.
    [[nodiscard]] std::string report() const;

private:
    int width_, height_;
    media2::MediaServer server_;   // owns library + layout + slate rendering
    ShaderGraph graph_;
    CollectionTree collections_;
    UsageIndex usage_;
    std::map<std::string, MaskStack> masks_;
    std::map<std::string, std::string> zoneMasks_; // zoneId -> mask name
    double grandMaster_ = 1;
    bool blackout_ = false;
    PipelineStats stats_{};
};

// Parse "scheme:rest" (scheme lowercased); no colon -> scheme "".
std::pair<std::string, std::string> splitContentRef(const std::string& ref);
std::optional<ledvideo::Pixel> parseHexColor(const std::string& s); // #rgb/#rrggbb

} // namespace lumen::media3
