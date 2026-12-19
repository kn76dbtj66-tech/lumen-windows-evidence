// C API over lumen::clone. See clone_c.h. TX OFF.
#include "lumen/clone/clone_c.h"
#include "lumen/clone/clone.hpp"
#include <algorithm>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>
struct LumenClone { lumen::clone::Engine engine; };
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
        std::memcpy(buf, err.data(), n); buf[n] = '\0';
    }
    return 0;
}
template <typename F>
int call(LumenClone* s, char* err, int cap, F&& f) {
    if (!s) return fail("sessione assente", err, cap);
    std::string e;
    return f(s->engine, e) ? 1 : fail(e, err, cap);
}
}  // namespace
extern "C" {
LumenClone* lumen_clone_create(void) { return new LumenClone(); }
void lumen_clone_destroy(LumenClone* s) { delete s; }
int lumen_clone_set_targets(LumenClone* s, const char* csv,
                             char* err, int cap) {
    if (!csv) return fail("target assenti", err, cap);
    std::vector<std::string> fixtures;
    std::istringstream in(csv); std::string item;
    while (std::getline(in, item, ','))
        if (!item.empty()) fixtures.push_back(item);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.setTargets(fixtures, er); });
}
int lumen_clone_set_scope(LumenClone* s, const char* scope,
                         char* err, int cap) {
    if (!scope) return fail("ambito assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.setScope(scope, er); });
}
int lumen_clone_set_source(LumenClone* s, const char* fixture,
                           char* err, int cap) {
    if (!fixture) return fail("sorgente assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.setSource(fixture, er); });
}
int lumen_clone_set_mode(LumenClone* s, const char* mode,
                         char* err, int cap) {
    if (!mode) return fail("modo assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.setMode(mode, er); });
}
int lumen_clone_begin_live(LumenClone* s, char* err, int cap) {
    return call(s, err, cap, [](auto& e, std::string& er) {
        return e.beginLive(er); });
}
int lumen_clone_add_live(LumenClone* s, const char* fixture,
                        const char* attribute, double value,
                        char* err, int cap) {
    if (!fixture || !attribute)
        return fail("fixture/attributo assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.addLive(fixture, attribute, value, er); });
}
int lumen_clone_finish_live(LumenClone* s, char* err, int cap) {
    return call(s, err, cap, [](auto& e, std::string& er) {
        return e.finishLive(er); });
}
int lumen_clone_import(LumenClone* s, const char* text,
                      char* err, int cap) {
    if (!text) return fail("testo assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.importText(text, er); });
}
int lumen_clone_undo(LumenClone* s) {
    return s && s->engine.undo() ? 1 : 0; }
int lumen_clone_redo(LumenClone* s) {
    return s && s->engine.redo() ? 1 : 0; }
int lumen_clone_can_undo(LumenClone* s) {
    return s && s->engine.canUndo() ? 1 : 0; }
int lumen_clone_can_redo(LumenClone* s) {
    return s && s->engine.canRedo() ? 1 : 0; }
int lumen_clone_state_json(LumenClone* s, char* buf, int cap) {
    return s ? writeText(s->engine.stateJson(), buf, cap) : 0; }
int lumen_clone_report(LumenClone* s, char* buf, int cap) {
    return s ? writeText(s->engine.report(), buf, cap) : 0; }
int lumen_clone_summary(LumenClone* s, char* buf, int cap) {
    return s ? writeText(s->engine.summary(), buf, cap) : 0; }
}  // extern "C"
