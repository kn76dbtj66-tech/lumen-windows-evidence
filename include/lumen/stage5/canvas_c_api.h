#pragma once
// Stable C ABI over lumen::stage5::StageCanvas for the QML bridge
// (src/app/stage_canvas_bridge.py). Demo/planning only, no output.
// Build: g++ -std=c++20 -O2 -fPIC -shared -Iinclude src/stage5/*.cpp
//   src/stage4/placement.cpp src/stage4/focus.cpp src/stage4/rigging.cpp
//   src/stage2/stage.cpp src/modules/common.cpp -o build/liblumen_stage5.so
#ifdef __cplusplus
extern "C" {
#endif
typedef struct LumenStageCanvas LumenStageCanvas;
LumenStageCanvas* lumen_stage_canvas_create(void);
void lumen_stage_canvas_destroy(LumenStageCanvas* c);
// fixturesJson: engine fixture-list array [{id,name,profile,mode,
// universe,address,footprint}]. Returns placed total, -1 on error.
int lumen_stage_canvas_sync_patch(LumenStageCanvas* c, const char* fixturesJson);
int lumen_stage_canvas_move(LumenStageCanvas* c, int fixtureId, double xM, double zM);
int lumen_stage_canvas_rotate(LumenStageCanvas* c, int fixtureId, double yawDeg);
int lumen_stage_canvas_hang(LumenStageCanvas* c, int fixtureId, const char* run, double distM);
int lumen_stage_canvas_distribute(LumenStageCanvas* c, const char* run);
void lumen_stage_canvas_set_grid(LumenStageCanvas* c, double gridM, int snap, double angleStepDeg);
int lumen_stage_canvas_set_venue(LumenStageCanvas* c, const char* kind,
    double stageW, double stageD, double roomW, double roomD,
    double ceiling, double fohDist);
int lumen_stage_canvas_set_truss(LumenStageCanvas* c, const char* kind,
    double widthM, double depthM, double trimM);
// String getters: copy into buf (NUL-terminated), return full length.
int lumen_stage_canvas_state_json(LumenStageCanvas* c, char* buf, int bufLen);
int lumen_stage_canvas_graph_json(LumenStageCanvas* c, char* buf, int bufLen);
int lumen_stage_canvas_project_json(LumenStageCanvas* c, char* buf, int bufLen);
int lumen_stage_canvas_load_project_json(LumenStageCanvas* c, const char* text);
int lumen_stage_canvas_last_error(LumenStageCanvas* c, char* buf, int bufLen);
#ifdef __cplusplus
}
#endif
