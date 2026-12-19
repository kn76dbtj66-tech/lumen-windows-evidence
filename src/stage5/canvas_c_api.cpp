// C ABI over StageCanvas — see canvas_c_api.h.
#include "lumen/stage5/canvas_c_api.h"
#include "lumen/stage5/canvas.hpp"
#include "detail_json.hpp"
#include <cstring>
#include <string>
#include <utility>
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
int writeIds(const std::vector<int>& ids, char* buf, int bufLen) {
  std::string s = "[";
  for (size_t i = 0; i < ids.size(); ++i) {
    if (i) s += ",";
    s += std::to_string(ids[i]);
  }
  s += "]";
  writeStr(s, buf, bufLen);
  return int(ids.size());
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
int lumen_stage_canvas_batch(LumenStageCanvas* c, const char* idsJson,
                             const char* op, double dx, double dz) {
  if (!c || !idsJson || !op) return 0;
  auto root = lumen::stage5::detail::parseJson(idsJson, &c->error);
  lumen::stage5::BatchOp bop;
  if (!root || root->type != lumen::stage5::detail::Json::Type::Arr) {
    if (c->error.empty()) c->error = "batch: ids must be a JSON array";
    return 0;
  }
  if (!lumen::stage5::batchOpFromString(op, &bop)) {
    c->error = std::string("batch: unknown op ") + op;
    return 0;
  }
  std::vector<int> ids;
  for (const auto& e : root->arr) ids.push_back(int(e.num));
  int n = c->canvas.batchTransform(ids, bop, dx, dz);
  c->error = c->canvas.lastError();
  return n;
}
int lumen_stage_canvas_select_rect(LumenStageCanvas* c, double x0, double z0,
                                   double x1, double z1, char* buf, int len) {
  if (!c) return -1;
  auto ids = c->canvas.selectInRect(x0, z0, x1, z1);
  c->error = c->canvas.lastError();
  return c->error.empty() ? writeIds(ids, buf, len) : -1;
}
int lumen_stage_canvas_select_polygon(LumenStageCanvas* c, const char* json,
                                      char* buf, int len) {
  if (!c || !json) return -1;
  auto root = lumen::stage5::detail::parseJson(json, &c->error);
  if (!root || root->type != lumen::stage5::detail::Json::Type::Arr) {
    if (c->error.empty()) c->error = "select-lasso: points must be [[x,z],...]";
    return -1;
  }
  std::vector<std::pair<double, double>> pts;
  for (const auto& e : root->arr) {
    if (e.type != lumen::stage5::detail::Json::Type::Arr || e.arr.size() != 2) {
      c->error = "select-lasso: each point must be [x,z]";
      return -1;
    }
    pts.emplace_back(e.arr[0].num, e.arr[1].num);
  }
  auto ids = c->canvas.selectInPolygon(pts);
  c->error = c->canvas.lastError();
  return c->error.empty() ? writeIds(ids, buf, len) : -1;
}
int lumen_stage_canvas_undo(LumenStageCanvas* c) {
  if (!c) return 0;
  bool ok = c->canvas.undo();
  c->error = c->canvas.lastError();
  return ok ? 1 : 0;
}
int lumen_stage_canvas_redo(LumenStageCanvas* c) {
  if (!c) return 0;
  bool ok = c->canvas.redo();
  c->error = c->canvas.lastError();
  return ok ? 1 : 0;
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
