// C API over lumen::progtools. See progtools_c.h. TX OFF.
#include "lumen/progtools/progtools_c.h"
#include "lumen/progtools/progtools.hpp"

#include <cstring>
#include <string>

struct LumenProgtools {
    lumen::progtools::Session session;
};

namespace {
int writeText(const std::string& text, char* buf, int cap) {
    const int need = int(text.size());
    if (!buf || cap <= need) return -(need + 1);
    std::memcpy(buf, text.data(), text.size());
    buf[text.size()] = '\0';
    return need;
}
int fail(const std::string& err, char* buf, int cap) {
    if (buf && cap > 0) {
        const std::size_t n = std::min(err.size(), std::size_t(cap - 1));
        std::memcpy(buf, err.data(), n);
        buf[n] = '\0';
    }
    return 0;
}
}  // namespace

extern "C" {

LumenProgtools* lumen_progtools_create(void) { return new LumenProgtools(); }
void lumen_progtools_destroy(LumenProgtools* s) { delete s; }

int lumen_progtools_begin_capture(LumenProgtools* s, const char* attribute,
                                  char* err, int err_cap) {
    if (!s || !attribute) return fail("sessione/attributo assente", err, err_cap);
    std::string e;
    return s->session.beginCapture(attribute, e) ? 1 : fail(e, err, err_cap);
}
int lumen_progtools_add_fixture(LumenProgtools* s, const char* fixture,
                                int has_current, double current,
                                char* err, int err_cap) {
    if (!s || !fixture) return fail("sessione/fixture assente", err, err_cap);
    std::string e;
    return s->session.addFixture(fixture, has_current != 0, current, e)
               ? 1 : fail(e, err, err_cap);
}
int lumen_progtools_add_fixture_grid(LumenProgtools* s,
                                     const char* fixture,
                                     int has_current, double current,
                                     double grid_x, double grid_y,
                                     char* err, int err_cap) {
    if (!s || !fixture) return fail("sessione/fixture assente", err, err_cap);
    std::string e;
    return s->session.addFixtureGrid(fixture, has_current != 0, current,
                                     grid_x, grid_y, e)
               ? 1 : fail(e, err, err_cap);
}
int lumen_progtools_finish_capture(LumenProgtools* s, char* err, int err_cap) {
    if (!s) return fail("sessione assente", err, err_cap);
    std::string e;
    return s->session.finishCapture(e) ? 1 : fail(e, err, err_cap);
}
int lumen_progtools_apply_op(LumenProgtools* s, const char* op, double a,
                             double b, unsigned int seed, char* err,
                             int err_cap) {
    if (!s || !op) return fail("sessione/op assente", err, err_cap);
    lumen::progtools::Op parsed;
    if (!lumen::progtools::opFromName(op, parsed))
        return fail(std::string("op sconosciuta: ") + op, err, err_cap);
    std::string e;
    return s->session.applyOp(parsed, a, b, seed, e) ? 1 : fail(e, err, err_cap);
}
int lumen_progtools_clear_preview(LumenProgtools* s, char* err, int err_cap) {
    if (!s) return fail("sessione assente", err, err_cap);
    std::string e;
    return s->session.clearPreview(e) ? 1 : fail(e, err, err_cap);
}
int lumen_progtools_undo(LumenProgtools* s) {
    return s && s->session.undo() ? 1 : 0;
}
int lumen_progtools_redo(LumenProgtools* s) {
    return s && s->session.redo() ? 1 : 0;
}
int lumen_progtools_can_undo(LumenProgtools* s) {
    return s && s->session.canUndo() ? 1 : 0;
}
int lumen_progtools_can_redo(LumenProgtools* s) {
    return s && s->session.canRedo() ? 1 : 0;
}
int lumen_progtools_state_json(LumenProgtools* s, char* buf, int cap) {
    return s ? writeText(s->session.stateJson(), buf, cap) : 0;
}
int lumen_progtools_report(LumenProgtools* s, char* buf, int cap) {
    return s ? writeText(s->session.report(), buf, cap) : 0;
}
int lumen_progtools_summary(LumenProgtools* s, char* buf, int cap) {
    return s ? writeText(s->session.summary(), buf, cap) : 0;
}

}  // extern "C"
