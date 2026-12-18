// LUMEN gltfimp C API implementation. See gltfimp_c.h.
#include "lumen/gltfimp/gltfimp_c.h"

#include <cstring>
#include <string>

#include "lumen/gltfimp/gltfimp.hpp"

using namespace lumen::gltfimp;

struct lumen_gltfimp {
    bool hasDocument = false;
    Document document;
    ValidationReport report;
    std::string lastError;
};

namespace {
int writeText(const std::string& text, char* buf, int cap) {
    if (!buf || cap <= 0) return -1;
    std::size_t n = std::min(text.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(buf, text.data(), n);
    buf[n] = '\0';
    return static_cast<int>(n);
}
int applyResult(lumen_gltfimp_t* h, ParseResult&& r) {
    if (!r.ok) {
        h->hasDocument = false;
        h->document = Document{};
        h->report = ValidationReport{};
        h->lastError = r.error + " at byte " + std::to_string(r.errorPos);
        return -1;
    }
    h->hasDocument = true;
    h->document = std::move(r.document);
    h->report = std::move(r.report);
    h->lastError.clear();
    return 0;
}
}  // namespace

extern "C" {

lumen_gltfimp_t* lumen_gltfimp_create(void) { return new lumen_gltfimp(); }
void lumen_gltfimp_destroy(lumen_gltfimp_t* h) { delete h; }

int lumen_gltfimp_parse_text(lumen_gltfimp_t* h, const char* json) {
    if (!h || !json) return -1;
    return applyResult(h, parse(json));
}
int lumen_gltfimp_seed_demo(lumen_gltfimp_t* h) {
    if (!h) return -1;
    return applyResult(h, parseDemo());
}
void lumen_gltfimp_clear(lumen_gltfimp_t* h) {
    if (!h) return;
    *h = lumen_gltfimp{};
}

int lumen_gltfimp_has_document(const lumen_gltfimp_t* h) {
    return h && h->hasDocument ? 1 : 0;
}
int lumen_gltfimp_node_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.nodes.size()) : 0;
}
int lumen_gltfimp_mesh_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.meshes.size()) : 0;
}
int lumen_gltfimp_material_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.materials.size()) : 0;
}
int lumen_gltfimp_accessor_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.accessors.size()) : 0;
}
int lumen_gltfimp_scene_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.scenes.size()) : 0;
}
int lumen_gltfimp_camera_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.cameras.size()) : 0;
}
int lumen_gltfimp_animation_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.animations.size()) : 0;
}
int lumen_gltfimp_max_depth(const lumen_gltfimp_t* h) {
    return h ? h->document.maxDepth() : -1;
}
int lumen_gltfimp_triangle_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.sceneTriangleCount()) : 0;
}
int lumen_gltfimp_vertex_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->document.sceneVertexCount()) : 0;
}
int lumen_gltfimp_error_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->report.errors()) : 0;
}
int lumen_gltfimp_warning_count(const lumen_gltfimp_t* h) {
    return h ? static_cast<int>(h->report.warnings()) : 0;
}
int lumen_gltfimp_bbox_valid(const lumen_gltfimp_t* h) {
    return h && h->document.sceneBBox().valid ? 1 : 0;
}
int lumen_gltfimp_bbox(const lumen_gltfimp_t* h, double* min_xyz, double* max_xyz) {
    if (!h || !min_xyz || !max_xyz) return -1;
    BBox box = h->document.sceneBBox();
    if (!box.valid) return -1;
    min_xyz[0] = box.min.x; min_xyz[1] = box.min.y; min_xyz[2] = box.min.z;
    max_xyz[0] = box.max.x; max_xyz[1] = box.max.y; max_xyz[2] = box.max.z;
    return 0;
}

int lumen_gltfimp_summary(const lumen_gltfimp_t* h, char* buf, int cap) {
    if (!h) return -1;
    if (!h->hasDocument)
        return writeText("Nessun documento glTF caricato (SIM).\n", buf, cap);
    std::string text = h->document.summaryText();
    char tail[128];
    std::snprintf(tail, sizeof tail, "validazione: %zu errori, %zu avvisi\n",
                  h->report.errors(), h->report.warnings());
    return writeText(text + tail, buf, cap);
}
int lumen_gltfimp_validation(const lumen_gltfimp_t* h, char* buf, int cap) {
    if (!h) return -1;
    return writeText(h->report.toText(), buf, cap);
}
int lumen_gltfimp_conversion(const lumen_gltfimp_t* h, char* buf, int cap) {
    if (!h) return -1;
    ConversionPlan plan = makeConversionPlan(Unit::Meters, Unit::Meters);
    std::string text = plan.description + "\n";
    BBox stage = plan.convertBBox(h->document.sceneBBox());
    if (stage.valid) {
        char line[256];
        std::snprintf(line, sizeof line,
                      "stage bbox m: [%.3f %.3f %.3f]..[%.3f %.3f %.3f]\n",
                      stage.min.x, stage.min.y, stage.min.z,
                      stage.max.x, stage.max.y, stage.max.z);
        text += line;
    }
    return writeText(text, buf, cap);
}
int lumen_gltfimp_encode_summary(const lumen_gltfimp_t* h, char* buf, int cap) {
    if (!h) return -1;
    return writeText(encodeSummary(summarize(h->document, h->report)), buf, cap);
}
int lumen_gltfimp_last_error(const lumen_gltfimp_t* h, char* buf, int cap) {
    if (!h) return -1;
    return writeText(h->lastError, buf, cap);
}
int lumen_gltfimp_decode_check(const lumen_gltfimp_t* h, const char* text) {
    if (!h || !text) return -1;
    Summary decoded;
    if (!decodeSummary(text, decoded)) return -1;
    return decoded == summarize(h->document, h->report) ? 0 : 1;
}

}  // extern "C"
