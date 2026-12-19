// C ABI over StageCanvas — see canvas_c_api.h.
#include "lumen/stage5/canvas_c_api.h"
#include "lumen/stage5/canvas.hpp"
#include "detail_json.hpp"
#include <cstring>
#include <string>
#include <vector>

struct LumenStageCanvas { lumen::stage5::StageCanvas canvas; std::string error; };

namespace {
int writeStr(const std::string& s, char* buf, int bufLen) {
  if (buf && bufLen > 0) {
    size_t n = std::min(s.size(), size_t(bufLen - 1));
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
  }
  return int(s.size());
}
} // namespace

extern "C" {
LumenStageCanvas* lumen_stage_canvas_create(void) {
  return new LumenStageCanvas();
}
void lumen_stage_canvas_destroy(LumenStageCanvas* c) { delete c; }

int lumen_stage_canvas_sync_patch(LumenStageCanvas* c, const char* json) {
  if (!c || !json) return -1;
  auto root = lumen::stage5::detail::parseJson(json, &c->error);
  if (!root || root->type != lumen::stage5::detail::Json::Type::Arr) {
    if (c->error.empty()) c->error = "patch sync: expected fixture array";
    return -1;
  }
  std::vector<lumen::stage5::CanvasFixture> list;
  for (const auto& e : root->arr) {
    lumen::stage5::CanvasFixture f;
    f.id = int(e.getNum("id"));
    f.name = e.getStr("name"); f.profileId = e.getStr("profile");
    f.modeName = e.getStr("mode");
    f.universe = int(e.getNum("universe", 1));
    f.address = int(e.getNum("address", 1));
    f.footprint = int(e.getNum("footprint"));
    if (f.id > 0) list.push_back(f);
  }
  return c->canvas.syncPatch(list).total;
}
int lumen_stage_canvas_move(LumenStageCanvas* c, int id, double x, double z) {
  if (!c) return 0;
  bool ok = c->canvas.moveFixture(id, x, z);
  c->error = c->canvas.lastError();
  return ok ? 1 : 0;
}
int lumen_stage_canvas_rotate(LumenStageCanvas* c, int id, double yaw) {
  if (!c) return 0;
  bool ok = c->canvas.rotateFixture(id, yaw);
  c->error = c->canvas.lastError();
  return ok ? 1 : 0;
}
int lumen_stage_canvas_hang(LumenStageCanvas* c, int id, const char* run,
                            double distM) {
  if (!c || !run) return 0;
  bool ok = c->canvas.hangFixture(id, run, distM);
  c->error = c->canvas.lastError();
  return ok ? 1 : 0;
}
int lumen_stage_canvas_distribute(LumenStageCanvas* c, const char* run) {
  return (c && run) ? c->canvas.distributeOnRun(run) : 0;
}
void lumen_stage_canvas_set_grid(LumenStageCanvas* c, double gridM, int snap,
                                 double angleStepDeg) {
  if (c) c->canvas.setGrid(gridM, snap != 0, angleStepDeg);
}
int lumen_stage_canvas_set_venue(LumenStageCanvas* c, const char* kind,
                                 double sw, double sd, double rw, double rd,
                                 double ceiling, double foh) {
  if (!c || !kind) return 0;
  bool ok = c->canvas.setVenue(kind, sw, sd, rw, rd, ceiling, foh);
  c->error = c->canvas.lastError();
  return ok ? 1 : 0;
}
int lumen_stage_canvas_set_truss(LumenStageCanvas* c, const char* kind,
                                 double w, double d, double trim) {
  if (!c || !kind) return 0;
  bool ok = c->canvas.setTruss(kind, w, d, trim);
  c->error = c->canvas.lastError();
  return ok ? 1 : 0;
}
int lumen_stage_canvas_state_json(LumenStageCanvas* c, char* buf, int len) {
  return c ? writeStr(c->canvas.stateJson(), buf, len) : 0;
}
int lumen_stage_canvas_graph_json(LumenStageCanvas* c, char* buf, int len) {
  return c ? writeStr(c->canvas.stageGraph().toJson(), buf, len) : 0;
}
int lumen_stage_canvas_project_json(LumenStageCanvas* c, char* buf, int len) {
  return c ? writeStr(c->canvas.toJson(), buf, len) : 0;
}
int lumen_stage_canvas_load_project_json(LumenStageCanvas* c, const char* text) {
  if (!c || !text) return 0;
  return c->canvas.fromJson(text, &c->error) ? 1 : 0;
}
int lumen_stage_canvas_last_error(LumenStageCanvas* c, char* buf, int len) {
  return c ? writeStr(c->error, buf, len) : 0;
}
} // extern "C"
