// LUMEN M8.01 — Quick3D scene & camera rig (demo/virtual only).
//
// Scene-graph + camera-rig model in metres (x right, y up, z toward the
// audience/FOH). The QML side renders this state with a real Qt Quick 3D
// View3D (verified importable in the project venv, PySide6 6.12.1); this
// C++ core owns the authoritative math: orbit/pan/zoom/dolly with smooth
// damping, preset views, look-at basis, perspective projection, ray-cast
// picking against fixture bounding spheres, frustum culling and
// distance LOD. No photometric claim, no DMX/network output.
#pragma once

#include <string>
#include <vector>

namespace lumen::scene3d {

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
};

double dot(const Vec3& a, const Vec3& b);
Vec3 cross(const Vec3& a, const Vec3& b);
double length(const Vec3& a);
Vec3 normalized(const Vec3& a);

enum class NodeKind { Floor, LedWall, Truss, Fixture, Performer, Prop, Group };

struct Node {
    int id = 0;
    std::string name;
    NodeKind kind = NodeKind::Prop;
    std::string family;        // fixture family (spot/wash/beam/bar) or ""
    int parent = -1;           // node id or -1 (scene root)
    Vec3 position;             // local, metres
    Vec3 size{0.4, 0.4, 0.4};  // full extents, metres
    double radius = 0.3;       // bounding-sphere radius, metres
    std::string color = "#6366f1";
    bool visible = true;
    bool pickable = true;
};

struct CameraState {
    Vec3 target{0, 2.0, -2.0};
    double yawDeg = 0;     // 0 = camera in front (+z) looking toward -z
    double pitchDeg = 10;  // elevation above target
    double dist = 18;      // metres from target
    double fovDeg = 45;    // vertical
    double nearM = 0.1;
    double farM = 200;
};

enum class Preset { Front = 0, Top = 1, Side = 2, Foh = 3 };
enum class Lod { High, Medium, Low };

class Scene3D {
  public:
    Scene3D() { buildDemo(); }

    void buildDemo();
    void reset() { buildDemo(); }

    const std::vector<Node>& nodes() const { return nodes_; }
    const Node* find(int id) const;
    Vec3 worldPosition(const Node& n) const;  // parent chain summed
    int selectedId() const { return selected_; }
    const std::string& lastError() const { return error_; }

    // Camera rig: edits move the goal; step() damps current toward it.
    const CameraState& camera() const { return cam_; }
    const CameraState& goal() const { return goal_; }
    std::string presetName() const { return preset_; }
    bool settled() const;
    void orbit(double dYawDeg, double dPitchDeg);
    void pan(double rightM, double upM);
    void zoom(double factor);    // >1 moves closer (dist / factor)
    void dolly(double deltaM);   // + moves closer
    void setFov(double deg);
    bool setNearFar(double nearM, double farM);
    void lookAt(Vec3 target);
    bool applyPreset(Preset p);
    void step(double dtSec);
    void settle() { cam_ = goal_; }

    // Derived camera geometry (from current, damped state).
    Vec3 cameraPosition() const;
    Vec3 forward() const;
    Vec3 right() const;
    Vec3 up() const;
    void setAspect(double w, double h);
    double aspect() const { return aspect_; }

    // Projection / picking / culling / LOD.
    // project(): normalized screen coords (0..1, y down) + depth; false if
    // behind the camera. radiusNdc is the bounding-sphere screen radius.
    bool project(Vec3 world, double& sx, double& sy, double& depth,
                 double& radiusNdc) const;
    int pick(double ndcX, double ndcY);  // selects + returns id, -1 = none
    bool select(int id);
    bool setVisible(int id, bool visible);
    bool isCulled(const Node& n) const;
    Lod lodOf(const Node& n) const;
    int culledCount() const;
    int visibleCount() const;

    // Persistence: camera + selection + node pos/visibility, atomic load.
    std::string saveJson() const;
    bool loadJson(const std::string& json);
    std::string stateJson() const;

  private:
    Node* findMut(int id);
    void clampGoal();
    std::vector<Node> nodes_;
    CameraState cam_, goal_;
    std::string preset_ = "front";
    int selected_ = -1;
    double aspect_ = 16.0 / 10.0;
    std::string error_;
};

const char* kindName(NodeKind k);
const char* lodName(Lod l);

}  // namespace lumen::scene3d

// C ABI for the Python/QML bridge (ctypes). Strings are owned by the
// engine and valid until the next call on it.
extern "C" {
void* lumen_scene3d_create_demo();
void lumen_scene3d_destroy(void* eng);
const char* lumen_scene3d_state_json(void* eng);
const char* lumen_scene3d_last_error(void* eng);
const char* lumen_scene3d_save(void* eng);
int lumen_scene3d_load(void* eng, const char* json);
int lumen_scene3d_orbit(void* eng, double dYaw, double dPitch);
int lumen_scene3d_pan(void* eng, double rightM, double upM);
int lumen_scene3d_zoom(void* eng, double factor);
int lumen_scene3d_dolly(void* eng, double deltaM);
int lumen_scene3d_set_fov(void* eng, double deg);
int lumen_scene3d_set_near_far(void* eng, double nearM, double farM);
int lumen_scene3d_preset(void* eng, int preset);
int lumen_scene3d_look_at(void* eng, double x, double y, double z);
int lumen_scene3d_step(void* eng, double dtSec);
int lumen_scene3d_settle(void* eng);
int lumen_scene3d_set_aspect(void* eng, double w, double h);
int lumen_scene3d_pick(void* eng, double ndcX, double ndcY);
int lumen_scene3d_select(void* eng, int id);
int lumen_scene3d_set_visible(void* eng, int id, int visible);
int lumen_scene3d_reset(void* eng);
}
