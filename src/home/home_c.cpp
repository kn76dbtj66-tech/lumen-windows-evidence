// C API over lumen::home. See home_c.h. TX OFF.
#include "lumen/home/home_c.h"
#include "lumen/home/home.hpp"
#include <algorithm>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>
struct LumenHome { lumen::home::Engine engine; };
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
int call(LumenHome* s, char* err, int cap, F&& f) {
    if (!s) return fail("sessione assente", err, cap);
    std::string e;
    return f(s->engine, e) ? 1 : fail(e, err, cap);
}
}  // namespace
extern "C" {
LumenHome* lumen_home_create(void) { return new LumenHome(); }
void lumen_home_destroy(LumenHome* s) { delete s; }
int lumen_home_set_selection(LumenHome* s, const char* csv,
                             char* err, int cap) {
    if (!csv) return fail("selezione assente", err, cap);
    std::vector<std::string> fixtures;
    std::istringstream in(csv); std::string item;
    while (std::getline(in, item, ','))
        if (!item.empty()) fixtures.push_back(item);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.setSelection(fixtures, er); });
}
int lumen_home_set_scope(LumenHome* s, const char* scope,
                         char* err, int cap) {
    if (!scope) return fail("ambito assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.setScope(scope, er); });
}
int lumen_home_set_home(LumenHome* s, const char* attribute, double value,
                        char* err, int cap) {
    if (!attribute) return fail("attributo assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.setHome(attribute, value, er); });
}
int lumen_home_remove_home(LumenHome* s, const char* attribute,
                           char* err, int cap) {
    if (!attribute) return fail("attributo assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.removeHome(attribute, er); });
}
int lumen_home_reset_homes(LumenHome* s, char* err, int cap) {
    return call(s, err, cap, [](auto& e, std::string& er) {
        return e.resetHomes(er); });
}
int lumen_home_begin_live(LumenHome* s, char* err, int cap) {
    return call(s, err, cap, [](auto& e, std::string& er) {
        return e.beginLive(er); });
}
int lumen_home_add_live(LumenHome* s, const char* fixture,
                        const char* attribute, double value,
                        char* err, int cap) {
    if (!fixture || !attribute)
        return fail("fixture/attributo assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.addLive(fixture, attribute, value, er); });
}
int lumen_home_finish_live(LumenHome* s, char* err, int cap) {
    return call(s, err, cap, [](auto& e, std::string& er) {
        return e.finishLive(er); });
}
int lumen_home_import(LumenHome* s, const char* text,
                      char* err, int cap) {
    if (!text) return fail("testo assente", err, cap);
    return call(s, err, cap, [&](auto& e, std::string& er) {
        return e.importText(text, er); });
}
int lumen_home_undo(LumenHome* s) {
    return s && s->engine.undo() ? 1 : 0; }
int lumen_home_redo(LumenHome* s) {
    return s && s->engine.redo() ? 1 : 0; }
int lumen_home_can_undo(LumenHome* s) {
    return s && s->engine.canUndo() ? 1 : 0; }
int lumen_home_can_redo(LumenHome* s) {
    return s && s->engine.canRedo() ? 1 : 0; }
int lumen_home_state_json(LumenHome* s, char* buf, int cap) {
    return s ? writeText(s->engine.stateJson(), buf, cap) : 0; }
int lumen_home_report(LumenHome* s, char* buf, int cap) {
    return s ? writeText(s->engine.report(), buf, cap) : 0; }
int lumen_home_summary(LumenHome* s, char* buf, int cap) {
    return s ? writeText(s->engine.summary(), buf, cap) : 0; }
}  // extern "C"
