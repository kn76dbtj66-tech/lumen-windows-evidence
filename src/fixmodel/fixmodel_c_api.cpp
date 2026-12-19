// C ABI over lumen::fixmodel — see fixmodel_c_api.h.
#include "lumen/fixmodel/fixmodel_c_api.h"
#include "lumen/fixmodel/fixmodel.hpp"

#include <cstring>
#include <string>

namespace {
thread_local std::string g_error;
int copyOut(const std::string& s, char* buf, int bufLen) {
  if (buf && bufLen > 0) {
    std::size_t n = std::min<std::size_t>(s.size(), (std::size_t)bufLen - 1);
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
  }
  return (int)s.size();
}
}  // namespace

extern "C" {
int lumen_fixmodel_catalog_json(char* buf, int bufLen) {
  g_error.clear();
  return copyOut(lumen::fixmodel::catalogJson(), buf, bufLen);
}
int lumen_fixmodel_model_json(const char* familyOrAlias, int lod,
                              char* buf, int bufLen) {
  using namespace lumen::fixmodel;
  auto m = generate(familyOrAlias ? familyOrAlias : "",
                    lod ? Lod::High : Lod::Low);
  if (m.parts.empty()) {
    g_error = std::string("unknown fixture family: ") +
              (familyOrAlias ? familyOrAlias : "(null)");
    return -1;
  }
  g_error.clear();
  return copyOut(toJson(m), buf, bufLen);
}
int lumen_fixmodel_validate_json(const char* text) {
  lumen::fixmodel::FixtureModel m;
  std::string err;
  if (!lumen::fixmodel::fromJson(text ? text : "", m, err)) {
    g_error = err;
    return 0;
  }
  g_error.clear();
  return 1;
}
int lumen_fixmodel_last_error(char* buf, int bufLen) {
  return copyOut(g_error, buf, bufLen);
}
}  // extern "C"
