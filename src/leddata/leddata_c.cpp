// C ABI over lumen::leddata (S19.91) for the Leddata QML bridge.
// Stateful handle; every intent is validated by the core registries /
// profile validator before it lands. Virtual data only, TX OFF.
#include "lumen/leddata/leddata_c.h"
#include "lumen/leddata/leddata.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::leddata;

struct lumen_leddata {
    WallRegistry registry;
    TemplateRegistry templates;
    Profile profile;
    WallFilter filter;
    WallSort sort = WallSort::id;
    bool descending = false;
    mutable std::string error;

    void sync_profile_walls() { profile.walls = registry.list(); }
};

namespace {

std::string str_or_empty(const char* s) { return s ? s : ""; }

int fail(lumen_leddata* h, std::string message) {
    if (h) h->error = std::move(message);
    return 0;
}

int copy_out(const std::string& text, char* out, int cap) {
    if (!out || cap <= 0) return 0;
    const std::size_t n =
        std::min<std::size_t>(text.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(out, text.data(), n);
    out[n] = '\0';
    return 1;
}

std::string json_escape(const std::string& s) {
    std::string r;
    for (char c : s) {
        switch (c) {
            case '"': r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n"; break;
            case '\r': r += "\\r"; break;
            case '\t': r += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    r += buf;
                } else {
                    r += c;
                }
        }
    }
    return r;
}

std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4g", v);
    return buf;
}

Wall demo_wall() {
    Wall wall;
    wall.id = "main-wall";
    wall.name = "Main Wall";
    wall.pixel_width = 1920;
    wall.pixel_height = 1080;
    wall.width_mm = 6000.0;
    wall.height_mm = 3375.0;
    wall.processor = "demo-processor";
    return wall;
}

}  // namespace

int lumen_leddata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Wall wall = demo_wall();
    WallRegistry registry;
    std::string error;
    registry.upsert(wall, &error);
    TemplateRegistry templates;
    Profile profile;
    profile.id = "show";
    profile.name = "Demo Show";
    profile.refresh_hz = 60;
    profile.walls = {wall};
    auto encoded = export_profile(profile, &error);
    auto restored =
        encoded ? import_profile(*encoded, &error) : std::optional<Profile>{};
    bool codec = restored && *restored == profile;
    out[0] = static_cast<double>(registry.list().size());
    out[1] = static_cast<double>(templates.list().size());
    out[2] = static_cast<double>(wall.pixel_width);
    out[3] = static_cast<double>(wall.pixel_height);
    out[4] = static_cast<double>(profile.refresh_hz);
    out[5] = encoded ? static_cast<double>(encoded->size()) : 0.0;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

lumen_leddata* lumen_leddata_create(void) {
    auto* h = new lumen_leddata();
    std::string error;
    h->registry.upsert(demo_wall(), &error);
    h->profile.id = "show";
    h->profile.name = "Demo Show";
    h->profile.refresh_hz = 60;
    h->profile.bit_depth = 8;
    h->profile.brightness = 1.0;
    h->profile.color_space = "sRGB";
    h->sync_profile_walls();
    return h;
}

void lumen_leddata_destroy(lumen_leddata* handle) { delete handle; }

int lumen_leddata_upsert_wall(lumen_leddata* h, const char* id,
                              const char* name, int pixel_width,
                              int pixel_height, double width_mm,
                              double height_mm, const char* processor) {
    if (!h) return 0;
    if (pixel_width < 0 || pixel_height < 0)
        return fail(h, "wall pixel dimensions must be positive");
    Wall wall;
    wall.id = str_or_empty(id);
    wall.name = str_or_empty(name);
    wall.pixel_width = static_cast<std::uint32_t>(pixel_width);
    wall.pixel_height = static_cast<std::uint32_t>(pixel_height);
    wall.width_mm = width_mm;
    wall.height_mm = height_mm;
    wall.processor = str_or_empty(processor);
    std::string error;
    if (!h->registry.upsert(wall, &error)) return fail(h, error);
    h->sync_profile_walls();
    h->error.clear();
    return 1;
}

int lumen_leddata_erase_wall(lumen_leddata* h, const char* id) {
    if (!h) return 0;
    if (!h->registry.erase(str_or_empty(id)))
        return fail(h, "wall not found: " + str_or_empty(id));
    h->sync_profile_walls();
    h->error.clear();
    return 1;
}

int lumen_leddata_search(lumen_leddata* h, const char* text, int sort_idx,
                         int descending) {
    if (!h) return 0;
    if (sort_idx < 0 || sort_idx > 4)
        return fail(h, "sort index out of range");
    h->filter = WallFilter{};
    h->filter.text = str_or_empty(text);
    h->sort = static_cast<WallSort>(sort_idx);
    h->descending = descending != 0;
    h->error.clear();
    return 1;
}

int lumen_leddata_instantiate_template(lumen_leddata* h,
                                       const char* template_id,
                                       const char* profile_id,
                                       const char* profile_name) {
    if (!h) return 0;
    std::string error;
    auto profile = h->templates.instantiate(str_or_empty(template_id),
                                            str_or_empty(profile_id),
                                            str_or_empty(profile_name),
                                            &error);
    if (!profile) return fail(h, error);
    profile->walls = h->registry.list();
    if (!validate(*profile, &error)) return fail(h, error);
    h->profile = *profile;
    h->error.clear();
    return 1;
}

int lumen_leddata_set_profile(lumen_leddata* h, int refresh_hz,
                              int bit_depth, double brightness_pct,
                              const char* color_space) {
    if (!h) return 0;
    if (refresh_hz < 0 || bit_depth < 0 || bit_depth > 255 ||
        !std::isfinite(brightness_pct))
        return fail(h, "profile values out of range");
    Profile next = h->profile;
    next.refresh_hz = static_cast<std::uint32_t>(refresh_hz);
    next.bit_depth = static_cast<std::uint8_t>(bit_depth);
    next.brightness = brightness_pct / 100.0;
    next.color_space = str_or_empty(color_space);
    std::string error;
    if (!validate(next, &error)) return fail(h, error);
    h->profile = std::move(next);
    h->error.clear();
    return 1;
}

int lumen_leddata_state_json(const lumen_leddata* h, char* out, int cap) {
    if (!h) return 0;
    const auto walls = h->registry.search(h->filter, h->sort, h->descending);
    const auto templates = h->templates.list();
    std::string error;
    auto encoded = export_profile(h->profile, &error);
    auto restored =
        encoded ? import_profile(*encoded, &error) : std::optional<Profile>{};
    const bool codec = restored && *restored == h->profile;

    std::string s = "{\"txOff\":true";
    s += ",\"wallCount\":" + std::to_string(h->registry.list().size());
    s += ",\"shownWalls\":" + std::to_string(walls.size());
    s += ",\"templateCount\":" + std::to_string(templates.size());
    s += ",\"encodedBytes\":" +
         std::to_string(encoded ? encoded->size() : std::size_t{0});
    s += ",\"codecOk\":";
    s += codec ? "true" : "false";
    s += ",\"searchText\":\"" + json_escape(h->filter.text) + "\"";
    s += ",\"profile\":{\"id\":\"" + json_escape(h->profile.id) +
         "\",\"name\":\"" + json_escape(h->profile.name) +
         "\",\"refreshHz\":" + std::to_string(h->profile.refresh_hz) +
         ",\"bitDepth\":" +
         std::to_string(static_cast<int>(h->profile.bit_depth)) +
         ",\"brightness\":" + num(h->profile.brightness * 100.0) +
         ",\"colorSpace\":\"" + json_escape(h->profile.color_space) + "\"}";
    s += ",\"walls\":[";
    bool first = true;
    for (const Wall& w : walls) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + json_escape(w.id) + "\",\"name\":\"" +
             json_escape(w.name) + "\",\"pixelWidth\":" +
             std::to_string(w.pixel_width) + ",\"pixelHeight\":" +
             std::to_string(w.pixel_height) + ",\"widthMm\":" +
             num(w.width_mm) + ",\"heightMm\":" + num(w.height_mm) +
             ",\"processor\":\"" + json_escape(w.processor) + "\"}";
    }
    s += "],\"templates\":[";
    first = true;
    for (const ProfileTemplate& t : templates) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + json_escape(t.id) + "\",\"name\":\"" +
             json_escape(t.name) + "\",\"refreshHz\":" +
             std::to_string(t.defaults.refresh_hz) + ",\"bitDepth\":" +
             std::to_string(static_cast<int>(t.defaults.bit_depth)) +
             ",\"colorSpace\":\"" + json_escape(t.defaults.color_space) +
             "\"}";
    }
    s += "]}";
    return copy_out(s, out, cap);
}

int lumen_leddata_encode(const lumen_leddata* h, char* out, int cap) {
    if (!h) return 0;
    std::string error;
    auto encoded = export_profile(h->profile, &error);
    if (!encoded) {
        h->error = error;
        return 0;
    }
    return copy_out(*encoded, out, cap);
}

int lumen_leddata_decode(lumen_leddata* h, const char* data) {
    if (!h || !data) return 0;
    std::string error;
    auto profile = import_profile(data, &error);
    if (!profile) return fail(h, error);
    WallRegistry registry;
    for (const Wall& w : profile->walls) {
        if (!registry.upsert(w, &error)) return fail(h, error);
    }
    h->registry = std::move(registry);
    h->profile = *profile;
    h->sync_profile_walls();
    h->error.clear();
    return 1;
}

const char* lumen_leddata_last_error(const lumen_leddata* h) {
    return h ? h->error.c_str() : "leddata handle is null";
}
