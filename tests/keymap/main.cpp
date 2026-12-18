// LUMEN keymap tests — S02.05. Standalone: g++ -std=c++20 -Iinclude
//   src/keymap/keymap.cpp src/keymap/keymap_c.cpp tests/keymap/main.cpp
#include "lumen/keymap/keymap.hpp"
#include "lumen/keymap/keymap_c.h"

#include <cstdio>
#include <string>

using namespace lumen::keymap;
static int checks = 0, failures = 0;
#define CHECK(cond)                                                     \
  do {                                                                  \
    ++checks;                                                           \
    if (!(cond)) {                                                      \
      ++failures;                                                       \
      std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);        \
    }                                                                   \
  } while (0)

int main() {
  // --- chord parse/format --------------------------------------------------
  auto c1 = parseChord("ctrl+shift+p");
  CHECK(c1 && c1->mods == (mod::Ctrl | mod::Shift) && c1->key == "P");
  CHECK(c1 && formatChord(*c1) == "Ctrl+Shift+P");
  CHECK(c1 && formatChord(*c1, Lang::It) == "Ctrl+Maiusc+P");
  auto c2 = parseChord("Cmd+K");
  CHECK(c2 && c2->mods == mod::Meta && formatChord(*c2) == "Super+K");
  auto c3 = parseChord("Option+F4");
  CHECK(c3 && c3->mods == mod::Alt && c3->key == "F4");
  CHECK(parseChord("Esc")->key == "Escape");
  CHECK(parseChord("Return")->key == "Enter");
  CHECK(parseChord("PgUp")->key == "PageUp");
  CHECK(parseChord("Spacebar")->key == "Space");
  CHECK(parseChord("Ctrl+,")->key == ",");
  CHECK(parseChord("F24").has_value());
  CHECK(!parseChord("F25"));
  CHECK(!parseChord(""));
  CHECK(!parseChord("Ctrl+"));
  CHECK(!parseChord("Ctrl+Shift"));       // modifier only
  CHECK(!parseChord("Ctrl+Ctrl+A"));      // duplicate modifier
  CHECK(!parseChord("Ctrl+A+B"));         // two keys
  CHECK(!parseChord("Ctrl+Banana"));      // unknown key
  CHECK(formatChord(*parseChord("Shift+Space"), Lang::It) == "Maiusc+Spazio");
  CHECK(formatChord(*parseChord("Ctrl+Enter"), Lang::It) == "Ctrl+Invio");

  // --- sequences -----------------------------------------------------------
  auto s1 = parseSequence("Ctrl+K Ctrl+S");
  CHECK(s1 && s1->chords.size() == 2);
  CHECK(s1 && formatSequence(*s1) == "Ctrl+K Ctrl+S");
  CHECK(parseSequence("Ctrl+K > Ctrl+S")->chords.size() == 2);
  CHECK(!parseSequence("Ctrl+A Ctrl+B Ctrl+C Ctrl+D"));  // >3 chords
  CHECK(!parseSequence("  "));

  // --- reserved + physical ---------------------------------------------------
  CHECK(isReservedChord(*parseChord("Alt+F4")));
  CHECK(isReservedChord(*parseChord("Ctrl+Alt+Delete")));
  CHECK(isReservedChord(*parseChord("Meta+L")));
  CHECK(!isReservedChord(*parseChord("Ctrl+S")));
  CHECK(reservedChords().size() >= 8);
  CHECK(isPhysicalOutputActionId("dmx.output.enable"));
  CHECK(isPhysicalOutputActionId("artnet.send"));
  CHECK(isPhysicalOutputActionId("laser.fire"));
  CHECK(isPhysicalOutputActionId("rdm.set_address"));
  CHECK(!isPhysicalOutputActionId("live.blackout_virtual"));
  CHECK(!isPhysicalOutputActionId("macro.run_safe"));
  CHECK(isValidActionId("live.go"));
  CHECK(!isValidActionId("LiveGo"));
  CHECK(!isValidActionId("nodot"));
  CHECK(!isValidActionId(".live.go"));

  // --- seeded registry -------------------------------------------------------
  Registry r;
  r.seedDefaults();
  CHECK(r.actionCount() >= 30);
  CHECK(r.bindingCount() >= r.actionCount());  // + secondary Ctrl+Y
  CHECK(r.conflicts().empty());
  CHECK(r.sequenceCount() >= 1);
  CHECK(r.unboundCount() == 0);
  CHECK(r.countInContext(Context::Live) >= 4);
  CHECK(r.countInContext(Context::Global) >= 10);
  CHECK(r.label("live.go", Lang::It).find("virtuale") != std::string::npos);
  CHECK(r.label("file.save", Lang::En) == "Save show");
  CHECK(r.label("file.save", Lang::It) == "Salva show");
  CHECK(r.macroInvocable("macro.run_safe"));
  CHECK(!r.macroInvocable("live.blackout_virtual"));  // confirm-only, not macro
  CHECK(!r.macroInvocable("nope.nope"));
  CHECK(r.macroSafeCount() > 0 && r.macroSafeCount() < r.actionCount());
  CHECK(r.validateAll().empty());
  CHECK(!r.summary(Lang::It).empty());
  CHECK(r.summary(Lang::En).find("macro-safe") != std::string::npos);

  // lookup + precedence + context isolation
  CHECK(r.lookupText("Space", Context::Live).value_or("") == "live.go");
  CHECK(r.lookupText("Space", Context::Timeline).value_or("") == "timeline.play_virtual");
  CHECK(!r.lookupText("Space", Context::Patch));       // no global Space
  CHECK(r.lookupText("Ctrl+S", Context::Patch).value_or("") == "file.save");
  CHECK(r.lookupText("Ctrl+Y", Context::Global).value_or("") == "edit.redo");
  CHECK(r.lookupText("Ctrl+K Ctrl+3", Context::Global).value_or("") == "view.stage3d_sequence");
  CHECK(!r.lookupText("Ctrl+K", Context::Global));     // prefix alone: no action
  auto pref = r.lookupPrefix(*parseSequence("Ctrl+K"), Context::Global);
  CHECK(pref.size() == 1 && pref[0] == "view.stage3d_sequence");
  CHECK(r.search("salva", Lang::It).size() >= 2);
  CHECK(r.search("workspace", Lang::En).size() >= 3);
  CHECK(r.search("", Lang::En).size() == static_cast<size_t>(r.actionCount()));

  // --- registration validation ---------------------------------------------
  Registry t;
  CHECK(t.registerAction({"a.one", "One", "Uno", Context::Global, "",
                          Category::View, true, true}, "Ctrl+1").ok());
  CHECK(t.registerAction({"a.one", "Dup", "Dup", Context::Global, "",
                          Category::View, true, true}, "Ctrl+2").err ==
        Err::DuplicateAction);
  CHECK(t.registerAction({"Bad Id", "X", "X", Context::Global, "",
                          Category::View, true, true}).err == Err::InvalidId);
  CHECK(t.registerAction({"a.two", "", "Due", Context::Global, "",
                          Category::View, true, true}).err == Err::MissingLabel);
  CHECK(t.registerAction({"sacn.send", "Send", "Invia", Context::Live, "",
                          Category::PlaybackVirtual, true, true}, "Ctrl+9").err ==
        Err::PhysicalOutputForbidden);
  CHECK(t.registerAction({"a.three", "Three", "Tre", Context::Global, "",
                          Category::View, true, true}, "Alt+F4").err ==
        Err::ReservedChord);
  CHECK(t.registerAction({"a.four", "Four", "Quattro", Context::Global, "",
                          Category::View, true, true}, "Ctrl+1").err ==
        Err::Conflict);
  CHECK(t.registerAction({"a.five", "Five", "Cinque", Context::Global, "",
                          Category::View, true, true}, "G").err ==
        Err::BareKeyNotAllowed);  // bare letter global would swallow typing
  CHECK(t.registerAction({"a.six", "Six", "Sei", Context::Live, "",
                          Category::View, true, true}, "G").ok());
  // Same chord, disjoint contexts: fine. Global vs specific: shadow allowed.
  CHECK(t.registerAction({"a.seven", "Seven", "Sette", Context::Patch, "",
                          Category::View, true, true}, "G").ok());
  CHECK(t.registerAction({"a.eight", "Eight", "Otto", Context::Live, "",
                          Category::View, true, true}, "Ctrl+1").ok());
  auto conf = t.conflicts();
  CHECK(conf.size() == 1 && conf[0].kind == ConflictKind::Shadow);
  CHECK(t.lookupText("Ctrl+1", Context::Live).value_or("") == "a.eight");
  CHECK(t.lookupText("Ctrl+1", Context::Patch).value_or("") == "a.one");
  // Prefix conflict refused both ways.
  CHECK(t.registerAction({"a.seq", "Seq", "Seq", Context::Global, "",
                          Category::View, true, true}, "Ctrl+K Ctrl+S").ok());
  CHECK(t.remap("a.one", "Ctrl+K").err == Err::PrefixConflict);
  CHECK(t.remap("a.one", "Ctrl+K Ctrl+S Ctrl+X").err == Err::PrefixConflict);

  // --- remap / unbind / undo / redo ------------------------------------------
  CHECK(r.remap("file.save", "Alt+F4").err == Err::ReservedChord);
  CHECK(r.remap("file.save", "Ctrl+C").err == Err::Conflict);
  CHECK(r.remap("file.save", "banana").err == Err::InvalidChord);
  CHECK(r.remap("nope.nope", "Ctrl+Q").err == Err::UnknownAction);
  CHECK(r.remap("focus.next", "Ctrl+Q").err == Err::NotRemappable);
  CHECK(r.remap("file.save", "Ctrl+Shift+S").ok());
  CHECK(r.remappedCount() == 1);
  CHECK(r.lookupText("Ctrl+Shift+S", Context::Global).value_or("") == "file.save");
  CHECK(!r.lookupText("Ctrl+S", Context::Global));
  CHECK(r.undo());
  CHECK(r.lookupText("Ctrl+S", Context::Global).value_or("") == "file.save");
  CHECK(r.redo());
  CHECK(r.lookupText("Ctrl+Shift+S", Context::Global).value_or("") == "file.save");
  CHECK(r.resetToDefault("file.save").ok());
  CHECK(r.lookupText("Ctrl+S", Context::Global).value_or("") == "file.save");
  CHECK(r.unbind("file.save").ok());
  CHECK(r.unbind("file.save").err == Err::NotBound);
  CHECK(r.unboundCount() == 1);
  CHECK(r.addBinding("file.save", "Ctrl+Alt+S").ok());  // AltGr warning, allowed
  CHECK(r.addBinding("file.save", "Ctrl+Alt+S").err == Err::Conflict);
  r.resetAll();
  CHECK(r.conflicts().empty() && r.unboundCount() == 0 && r.remappedCount() == 0);

  // --- persistence -------------------------------------------------------------
  CHECK(r.remap("help.shortcuts", "Ctrl+K Ctrl+H").ok());
  CHECK(r.unbind("macro.run_safe").ok());
  std::string enc = r.encode();
  CHECK(enc.rfind("LUMEN-KEYMAP\t1\n", 0) == 0);
  Registry r2;
  r2.seedDefaults();
  CHECK(r2.decode(enc).ok());
  CHECK(r2.bindings().size() == r.bindings().size());
  CHECK(r2.lookupText("Ctrl+K Ctrl+H", Context::Global).value_or("") == "help.shortcuts");
  CHECK(r2.bindingsFor("macro.run_safe").empty());
  CHECK(r2.encode() == enc);  // stable round-trip
  // Corrupt checksum / unknown action / reserved in file: atomic refusal.
  std::string bad = enc;
  bad[20] = (bad[20] == 'x' ? 'y' : 'x');
  int before = r2.bindingCount();
  CHECK(r2.decode(bad).err == Err::DecodeError);
  CHECK(r2.bindingCount() == before);
  CHECK(r2.decode("LUMEN-KEYMAP\t99\n").err == Err::DecodeError);
  CHECK(r2.decode("garbage").err == Err::DecodeError);
  CHECK(r2.decode("LUMEN-KEYMAP\t1\nB\tnope.nope\tCtrl+Q\t1\t0\n").err ==
        Err::DecodeError);
  CHECK(r2.decode("LUMEN-KEYMAP\t1\nB\tfile.save\tAlt+F4\t1\t0\n").err ==
        Err::DecodeError);
  CHECK(r2.decode("LUMEN-KEYMAP\t1\nB\tfile.save\tCtrl+C\t1\t0\n"
                  "B\tedit.copy\tCtrl+C\t1\t0\n").err == Err::DecodeError);
  CHECK(r2.bindingCount() == before);  // still untouched

  // --- labels / names -----------------------------------------------------------
  CHECK(contextName(Context::Stage3D, Lang::It) == "Palco 3D");
  CHECK(categoryName(Category::PlaybackVirtual, Lang::It) == "Playback virtuale");
  CHECK(errName(Err::ReservedChord, Lang::It).find("riservata") != std::string::npos);
  CHECK(conflictKindName(ConflictKind::Shadow, Lang::En).find("shadow") != std::string::npos);

  // --- C API ---------------------------------------------------------------------
  lumen_keymap_t* h = lumen_keymap_create();
  CHECK(h != nullptr);
  CHECK(lumen_keymap_demo_run(h) == 0);
  CHECK(lumen_keymap_demo_run(h) == 0);  // idempotent
  CHECK(lumen_keymap_action_count(h) >= 30);
  CHECK(lumen_keymap_conflict_count(h) == 0);
  CHECK(lumen_keymap_sequence_count(h) >= 2);
  CHECK(lumen_keymap_macro_safe_count(h) > 0);
  CHECK(lumen_keymap_reserved_rejected(h) == 1);
  CHECK(lumen_keymap_conflict_rejected(h) == 1);
  CHECK(lumen_keymap_physical_rejected(h) == 1);
  CHECK(lumen_keymap_remap_ok(h) == 1);
  CHECK(lumen_keymap_roundtrip_ok(h) == 1);
  CHECK(lumen_keymap_lookup_ok(h) == 1);
  char buf[512];
  CHECK(lumen_keymap_summary(h, buf, sizeof buf) > 0);
  CHECK(std::string(buf).find("Scorciatoie") != std::string::npos);
  CHECK(lumen_keymap_summary(h, buf, 4) == 3);  // truncation safe
  CHECK(lumen_keymap_summary(nullptr, buf, sizeof buf) == -1);
  lumen_keymap_destroy(h);
  lumen_keymap_destroy(nullptr);

  std::printf("keymap: %d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
