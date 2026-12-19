#include "lumen/persist/mvr.hpp"

#include "lumen/persist/xml.hpp"
#include "lumen/persist/zip.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lumen::persist::mvr {
namespace {

// API paths are UTF-8; std::filesystem::path(std::string) would decode
// them with the ANSI code page on Windows and mangle non-ASCII names.
std::filesystem::path utf8Path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

int toInt(const std::string& s, int fallback = 0) {
    if (s.empty()) return fallback;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    return end == s.c_str() ? fallback : static_cast<int>(v);
}
std::string childText(const xml::Node& n, const char* name) {
    const xml::Node* c = n.child(name);
    return c ? c->text : std::string{};
}
// MVR matrix text: "{1,0,0}{0,1,0}{0,0,1}{x,y,z}" (rotation rows + position).
bool parseMatrix(const std::string& text, std::array<double, 12>& m) {
    std::vector<double> values;
    const char* p = text.c_str();
    while (*p) {
        char* end = nullptr;
        const double v = std::strtod(p, &end);
        if (end != p) {
            values.push_back(v);
            p = end;
        } else {
            ++p;
        }
    }
    if (values.size() != 12) return false;
    for (std::size_t i = 0; i < 12; ++i) m[i] = values[i];
    return true;
}
bool isObjectKind(const std::string& n) {
    return n == "Truss" || n == "Support" || n == "SceneObject" ||
           n == "FocusPoint" || n == "GroupObject" || n == "VideoScreen" ||
           n == "Projector" || n == "Laser" || n == "MVRObject";
}
void walk(const xml::Node& node, const std::string& layer, Scene& scene) {
    for (const auto& c : node.children) {
        if (c.name == "Fixture") {
            Fixture fx;
            fx.name = c.attrOr("name", c.attrOr("Name"));
            fx.uuid = c.attrOr("uuid", c.attrOr("UUID"));
            fx.fixtureId = childText(c, "FixtureID");
            fx.gdtfSpec = childText(c, "GDTFSpec");
            fx.gdtfMode = childText(c, "GDTFMode");
            fx.layer = layer;
            if (const xml::Node* addrs = c.child("Addresses")) {
                if (const xml::Node* a = addrs->child("Address")) {
                    fx.dmxBreak = toInt(a->attrOr("break", "0"));
                    fx.absoluteAddress = toInt(a->text);
                }
            }
            if (fx.absoluteAddress > 0) {
                fx.universe = (fx.absoluteAddress - 1) / 512 + 1;
                fx.address = (fx.absoluteAddress - 1) % 512 + 1;
            }
            fx.matrix = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
            fx.hasMatrix = parseMatrix(childText(c, "Matrix"), fx.matrix);
            scene.fixtures.push_back(std::move(fx));
        } else if (isObjectKind(c.name)) {
            SceneObject obj;
            obj.kind = c.name;
            obj.name = c.attrOr("name", c.attrOr("Name"));
            obj.uuid = c.attrOr("uuid", c.attrOr("UUID"));
            obj.layer = layer;
            scene.objects.push_back(std::move(obj));
            walk(c, layer, scene); // GroupObject may nest fixtures
        } else {
            walk(c, layer, scene);
        }
    }
}

} // namespace

Result parseXml(const std::string& text) {
    Result r;
    const auto doc = xml::parse(text);
    if (!doc.ok) { r.error = "mvr: XML error: " + doc.error; return r; }
    const xml::Node* root = &doc.root;
    if (root->name != "GeneralSceneDescription") {
        const xml::Node* found = root->find("GeneralSceneDescription");
        if (!found) { r.error = "mvr: no GeneralSceneDescription element"; return r; }
        root = found;
    }
    r.scene.provider = root->attrOr("provider");
    r.scene.providerVersion = root->attrOr("providerVersion");
    const xml::Node* sceneNode = root->child("Scene");
    if (!sceneNode) { r.error = "mvr: no Scene element"; return r; }
    const xml::Node* layers = sceneNode->child("Layers");
    if (layers) {
        for (const xml::Node* layer : layers->childrenNamed("Layer")) {
            const std::string name = layer->attrOr("name", layer->attrOr("Name"));
            r.scene.layers.push_back(name);
            walk(*layer, name, r.scene);
        }
    } else {
        walk(*sceneNode, {}, r.scene);
    }
    r.ok = true;
    return r;
}

Result parseFile(const std::string& path) {
    std::ifstream in(utf8Path(path), std::ios::binary);
    if (!in) {
        Result r;
        r.error = "mvr: cannot open " + path;
        return r;
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                    std::istreambuf_iterator<char>());
    if (zip::looksLikeZip(bytes)) {
        const auto archive = zip::openBytes(std::move(bytes));
        if (!archive.ok) {
            Result r;
            r.error = "mvr: " + archive.error;
            return r;
        }
        std::string xmlText, error;
        if (!archive.extractText("GeneralSceneDescription.xml", xmlText, error)) {
            Result r;
            r.error = "mvr: " + error;
            return r;
        }
        return parseXml(xmlText);
    }
    return parseXml(std::string(reinterpret_cast<const char*>(bytes.data()),
                                bytes.size()));
}

} // namespace lumen::persist::mvr
