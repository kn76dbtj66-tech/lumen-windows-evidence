// LUMEN keymap C API — S02.05. Demo/virtual only.
#include "lumen/keymap/keymap_c.h"
#include "lumen/keymap/keymap.hpp"

#include <cstring>
#include <string>

using namespace lumen::keymap;

struct lumen_keymap {
  Registry reg;
  bool reservedRejected = false, conflictRejected = false;
  bool physicalRejected = false, remapOk = false;
  bool roundtripOk = false, lookupOk = false;
};

extern "C" {

lumen_keymap_t* lumen_keymap_create(void) { return new lumen_keymap(); }
void lumen_keymap_destroy(lumen_keymap_t* h) { delete h; }

int lumen_keymap_demo_run(lumen_keymap_t* h) {
  if (!h) return -1;
  h->reg.seedDefaults();
  // Reserved OS chord must be refused.
  h->reservedRejected = h->reg.remap("file.save", "Alt+F4").err == Err::ReservedChord;
  // Exact conflict with edit.copy (Ctrl+C, Global) must be refused.
  h->conflictRejected = h->reg.remap("file.save", "Ctrl+C").err == Err::Conflict;
  // Physical-output action registration must be refused (macro-safe).
  h->physicalRejected =
      h->reg.registerAction({"dmx.output.enable", "Enable DMX output",
                             "Abilita uscita DMX", Context::Live, "",
                             Category::PlaybackVirtual, true, true},
                            "Ctrl+Shift+O")
          .err == Err::PhysicalOutputForbidden;
  // Valid remap to a chord sequence, then resolve it in context.
  h->remapOk = h->reg.remap("help.shortcuts", "Ctrl+K Ctrl+H").ok();
  auto hit = h->reg.lookupText("Ctrl+K Ctrl+H", Context::Global);
  auto go = h->reg.lookupText("Space", Context::Live);
  auto prefix = h->reg.lookupPrefix(*parseSequence("Ctrl+K"), Context::Global);
  h->lookupOk = hit && *hit == "help.shortcuts" && go && *go == "live.go" &&
                prefix.size() >= 2;  // help.shortcuts + view.stage3d_sequence
  // Persistence round-trip into a fresh seeded registry.
  std::string encoded = h->reg.encode();
  Registry other;
  other.seedDefaults();
  h->roundtripOk = other.decode(encoded).ok() &&
                   other.bindings().size() == h->reg.bindings().size() &&
                   other.lookupText("Ctrl+K Ctrl+H", Context::Global) == hit;
  bool ok = h->reservedRejected && h->conflictRejected && h->physicalRejected &&
            h->remapOk && h->lookupOk && h->roundtripOk &&
            h->reg.conflicts().empty();
  return ok ? 0 : -2;
}

int lumen_keymap_action_count(const lumen_keymap_t* h) { return h ? h->reg.actionCount() : -1; }
int lumen_keymap_binding_count(const lumen_keymap_t* h) { return h ? h->reg.bindingCount() : -1; }
int lumen_keymap_conflict_count(const lumen_keymap_t* h) {
  return h ? static_cast<int>(h->reg.conflicts().size()) : -1;
}
int lumen_keymap_sequence_count(const lumen_keymap_t* h) { return h ? h->reg.sequenceCount() : -1; }
int lumen_keymap_macro_safe_count(const lumen_keymap_t* h) { return h ? h->reg.macroSafeCount() : -1; }
int lumen_keymap_reserved_rejected(const lumen_keymap_t* h) { return h && h->reservedRejected ? 1 : 0; }
int lumen_keymap_conflict_rejected(const lumen_keymap_t* h) { return h && h->conflictRejected ? 1 : 0; }
int lumen_keymap_physical_rejected(const lumen_keymap_t* h) { return h && h->physicalRejected ? 1 : 0; }
int lumen_keymap_remap_ok(const lumen_keymap_t* h) { return h && h->remapOk ? 1 : 0; }
int lumen_keymap_roundtrip_ok(const lumen_keymap_t* h) { return h && h->roundtripOk ? 1 : 0; }
int lumen_keymap_lookup_ok(const lumen_keymap_t* h) { return h && h->lookupOk ? 1 : 0; }

int lumen_keymap_summary(const lumen_keymap_t* h, char* buf, int cap) {
  if (!h || !buf || cap <= 0) return -1;
  std::string s = h->reg.summary(Lang::It);
  size_t n = std::min(s.size(), static_cast<size_t>(cap - 1));
  std::memcpy(buf, s.data(), n);
  buf[n] = '\0';
  return static_cast<int>(n);
}

}  // extern "C"
