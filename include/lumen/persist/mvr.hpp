#pragma once
// MVR (My Virtual Rig) scene import concept parser: layers, fixtures with
// GDTF reference/mode, DMX address and position matrix; other scene objects
// (trusses, supports, generic objects) are counted with their names.
// Accepts a bare GeneralSceneDescription.xml or an .mvr ZIP container.
#include <array>
#include <string>
#include <vector>

namespace lumen::persist::mvr {

struct Fixture {
    std::string name;
    std::string uuid;
    std::string fixtureId;
    std::string gdtfSpec; // referenced .gdtf file name
    std::string gdtfMode;
    int dmxBreak = 0;
    int absoluteAddress = 0; // as stored in MVR (1-based across universes)
    int universe = 0;        // derived: (absoluteAddress-1)/512 + 1
    int address = 0;         // derived: (absoluteAddress-1)%512 + 1
    std::array<double, 12> matrix{}; // 3x4 row-major, identity-ish default
    bool hasMatrix = false;
    std::string layer;
};

struct SceneObject {
    std::string kind; // element name: Truss, Support, SceneObject, ...
    std::string name;
    std::string uuid;
    std::string layer;
};

struct Scene {
    std::string provider;
    std::string providerVersion;
    std::vector<std::string> layers;
    std::vector<Fixture> fixtures;
    std::vector<SceneObject> objects;
};

struct Result {
    bool ok = false;
    std::string error;
    Scene scene;
};

Result parseFile(const std::string& path); // .mvr zip or .xml
Result parseXml(const std::string& xml);

} // namespace lumen::persist::mvr
