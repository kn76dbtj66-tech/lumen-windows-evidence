// LUMEN keymap — S02.05 implementation. C++20 stdlib only, demo/virtual only.
#include "lumen/keymap/keymap.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace lumen::keymap {
namespace {

std::string trim(const std::string& s) {
  size_t b = 0, e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return s.substr(b, e - b);
}
std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  while (true) {
    size_t p = s.find(sep, start);
    out.push_back(s.substr(start, p == std::string::npos ? p : p - start));
    if (p == std::string::npos) break;
    start = p + 1;
  }
  return out;
}
bool contains(const std::string& hay, const std::string& needle) {
  return hay.find(needle) != std::string::npos;
}

// Canonical key table: lowercase alias -> canonical name.
const std::map<std::string, std::string>& keyAliases() {
  static const std::map<std::string, std::string> m = {
      {"space", "Space"}, {"spacebar", "Space"}, {"enter", "Enter"},
      {"return", "Enter"}, {"esc", "Escape"}, {"escape", "Escape"},
      {"tab", "Tab"}, {"backspace", "Backspace"}, {"bksp", "Backspace"},
      {"delete", "Delete"}, {"del", "Delete"}, {"canc", "Delete"},
      {"insert", "Insert"}, {"ins", "Insert"}, {"home", "Home"},
      {"end", "End"}, {"pageup", "PageUp"}, {"pgup", "PageUp"},
      {"pagedown", "PageDown"}, {"pgdn", "PageDown"}, {"pgdown", "PageDown"},
      {"up", "Up"}, {"down", "Down"}, {"left", "Left"}, {"right", "Right"},
      {"minus", "-"}, {"plus", "="}, {"comma", ","}, {"period", "."},
      {"dot", "."}, {"slash", "/"}, {"backslash", "\\"}, {"semicolon", ";"},
      {"apostrophe", "'"}, {"bracketleft", "["}, {"bracketright", "]"},
      {"backquote", "`"}, {"grave", "`"}};
  return m;
}
bool isPunctKey(const std::string& k) {
  return k.size() == 1 && std::string(",./;'[]-=\\`").find(k[0]) != std::string::npos;
}
bool isFunctionKey(const std::string& k) {
  if (k.size() < 2 || k[0] != 'F') return false;
  for (size_t i = 1; i < k.size(); ++i)
    if (!std::isdigit(static_cast<unsigned char>(k[i]))) return false;
  int n = std::stoi(k.substr(1));
  return n >= 1 && n <= 24;
}
bool isBareSafeKey(const std::string& k) {  // usable unmodified anywhere
  return isFunctionKey(k) || k == "Escape" || k == "Tab" || k == "Up" ||
         k == "Down" || k == "Left" || k == "Right" || k == "Home" ||
         k == "End" || k == "PageUp" || k == "PageDown";
}
bool contextOverlaps(Context a, Context b) {
  return a == b || a == Context::Global || b == Context::Global;
}
bool workspaceOverlaps(const std::string& a, const std::string& b) {
  return a.empty() || b.empty() || a == b;
}
bool isPrefixOf(const Sequence& a, const Sequence& b) {
  if (a.chords.size() >= b.chords.size()) return false;
  return std::equal(a.chords.begin(), a.chords.end(), b.chords.begin());
}
std::uint32_t fnv1a(const std::string& s) {
  std::uint32_t h = 2166136261u;
  for (unsigned char c : s) { h ^= c; h *= 16777619u; }
  return h;
}
std::string hex8(std::uint32_t v) {
  const char* d = "0123456789abcdef";
  std::string out(8, '0');
  for (int i = 7; i >= 0; --i) { out[static_cast<size_t>(i)] = d[v & 0xF]; v >>= 4; }
  return out;
}

}  // namespace

std::optional<Chord> parseChord(const std::string& text, std::string* why) {
  auto fail = [&](const std::string& w) -> std::optional<Chord> {
    if (why) *why = w;
    return std::nullopt;
  };
  std::string t = trim(text);
  if (t.empty()) return fail("empty chord");
  // Split on '+', but a trailing "++" means the '+'/'=' key is not supported;
  // empty tokens (leading/trailing/doubled '+') are invalid.
  std::vector<std::string> parts = split(t, '+');
  Chord c;
  bool haveKey = false;
  for (const std::string& raw : parts) {
    std::string p = trim(raw);
    if (p.empty()) return fail("empty token in chord '" + text + "'");
    std::string lp = lower(p);
    std::uint8_t bit = 0;
    if (lp == "ctrl" || lp == "control") bit = mod::Ctrl;
    else if (lp == "alt" || lp == "option" || lp == "opt") bit = mod::Alt;
    else if (lp == "shift") bit = mod::Shift;
    else if (lp == "meta" || lp == "cmd" || lp == "command" || lp == "win" ||
             lp == "super") bit = mod::Meta;
    if (bit) {
      if (c.mods & bit) return fail("duplicate modifier '" + p + "'");
      c.mods = static_cast<std::uint8_t>(c.mods | bit);
      continue;
    }
    if (haveKey) return fail("more than one key in chord '" + text + "'");
    haveKey = true;
    if (p.size() == 1) {
      char ch = p[0];
      if (std::isalpha(static_cast<unsigned char>(ch)))
        c.key = std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
      else if (std::isdigit(static_cast<unsigned char>(ch)) || isPunctKey(p))
        c.key = p;
      else
        return fail("unsupported key '" + p + "'");
    } else {
      auto it = keyAliases().find(lp);
      if (it != keyAliases().end()) c.key = it->second;
      else if ((lp[0] == 'f') && isFunctionKey("F" + lp.substr(1)))
        c.key = "F" + lp.substr(1);
      else
        return fail("unknown key '" + p + "'");
    }
  }
  if (!haveKey) return fail("modifier-only chord '" + text + "'");
  return c;
}

std::optional<Sequence> parseSequence(const std::string& text, std::string* why) {
  std::string t = trim(text);
  if (t.empty()) { if (why) *why = "empty sequence"; return std::nullopt; }
  std::replace(t.begin(), t.end(), '>', ' ');
  Sequence seq;
  for (const std::string& tok : split(t, ' ')) {
    if (trim(tok).empty()) continue;
    auto c = parseChord(tok, why);
    if (!c) return std::nullopt;
    seq.chords.push_back(*c);
  }
  if (seq.chords.empty()) { if (why) *why = "empty sequence"; return std::nullopt; }
  if (seq.chords.size() > 3) {
    if (why) *why = "sequence longer than 3 chords";
    return std::nullopt;
  }
  return seq;
}

std::string formatChord(const Chord& c, Lang lang) {
  std::string out;
  auto add = [&](const std::string& s) { if (!out.empty()) out += "+"; out += s; };
  if (c.mods & mod::Ctrl) add("Ctrl");
  if (c.mods & mod::Alt) add("Alt");
  if (c.mods & mod::Shift) add(lang == Lang::It ? "Maiusc" : "Shift");
  if (c.mods & mod::Meta) add("Super");
  std::string key = c.key;
  if (lang == Lang::It) {
    if (key == "Space") key = "Spazio";
    else if (key == "Enter") key = "Invio";
    else if (key == "Delete") key = "Canc";
    else if (key == "Up") key = "Su";
    else if (key == "Down") key = "Giù";
    else if (key == "Left") key = "Sinistra";
    else if (key == "Right") key = "Destra";
    else if (key == "PageUp") key = "PagSu";
    else if (key == "PageDown") key = "PagGiù";
    else if (key == "Home") key = "Inizio";
    else if (key == "End") key = "Fine";
  }
  add(key);
  return out;
}
std::string formatSequence(const Sequence& s, Lang lang) {
  std::string out;
  for (const Chord& c : s.chords) {
    if (!out.empty()) out += " ";
    out += formatChord(c, lang);
  }
  return out;
}

std::vector<Chord> reservedChords() {
  // OS/window-manager chords a user remap must never steal.
  static const std::vector<Chord> r = {
      {static_cast<std::uint8_t>(mod::Ctrl | mod::Alt), "Delete"},
      {static_cast<std::uint8_t>(mod::Ctrl | mod::Shift), "Escape"},
      {mod::Alt, "F4"}, {mod::Alt, "Tab"},
      {static_cast<std::uint8_t>(mod::Alt | mod::Shift), "Tab"},
      {mod::Meta, "L"}, {mod::Meta, "Tab"}, {mod::Meta, "D"},
      {static_cast<std::uint8_t>(mod::Ctrl | mod::Alt), "Backspace"}};
  return r;
}
bool isReservedChord(const Chord& c) {
  for (const Chord& r : reservedChords()) if (r == c) return true;
  return false;
}

bool isPhysicalOutputActionId(const std::string& id) {
  std::string s = lower(id);
  static const char* bad[] = {"transmit", ".tx", "tx.", "physical", "laser.fire",
                              "laser.on", "rdm.set", "rdm.write", "artnet.send",
                              "sacn.send", "dmx.output", "output.enable",
                              "hardware.enable", "fire.pyro", "pyro."};
  for (const char* b : bad) if (contains(s, b)) return true;
  return false;
}
bool isValidActionId(const std::string& id) {
  if (id.size() < 3 || id.size() > 64) return false;
  if (!std::isalpha(static_cast<unsigned char>(id.front()))) return false;
  bool dot = false;
  for (char ch : id) {
    if (ch == '.') { dot = true; continue; }
    if (!(std::islower(static_cast<unsigned char>(ch)) ||
          std::isdigit(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-'))
      return false;
  }
  return dot && id.back() != '.';
}

std::string contextName(Context c, Lang lang) {
  bool it = lang == Lang::It;
  switch (c) {
    case Context::Global: return it ? "Globale" : "Global";
    case Context::Live: return "Live";
    case Context::Programmer: return "Programmer";
    case Context::Patch: return "Patch";
    case Context::Stage3D: return it ? "Palco 3D" : "Stage 3D";
    case Context::Timeline: return "Timeline";
    case Context::Editor: return it ? "Editor" : "Editor";
    case Context::Dialog: return it ? "Finestra" : "Dialog";
    case Context::TextInput: return it ? "Testo" : "Text input";
  }
  return "?";
}
std::string categoryName(Category c, Lang lang) {
  bool it = lang == Lang::It;
  switch (c) {
    case Category::Navigation: return it ? "Navigazione" : "Navigation";
    case Category::Editing: return it ? "Modifica" : "Editing";
    case Category::PlaybackVirtual: return it ? "Playback virtuale" : "Virtual playback";
    case Category::View: return it ? "Vista" : "View";
    case Category::File: return "File";
    case Category::Help: return it ? "Aiuto" : "Help";
    case Category::Focus: return it ? "Fuoco" : "Focus";
    case Category::Macro: return "Macro";
  }
  return "?";
}
std::string errName(Err e, Lang lang) {
  bool it = lang == Lang::It;
  switch (e) {
    case Err::Ok: return "OK";
    case Err::InvalidChord: return it ? "Combinazione non valida" : "Invalid chord";
    case Err::InvalidId: return it ? "Id azione non valido" : "Invalid action id";
    case Err::MissingLabel: return it ? "Etichetta mancante" : "Missing label";
    case Err::DuplicateAction: return it ? "Azione duplicata" : "Duplicate action";
    case Err::UnknownAction: return it ? "Azione sconosciuta" : "Unknown action";
    case Err::NotRemappable: return it ? "Non rimappabile" : "Not remappable";
    case Err::ReservedChord: return it ? "Combinazione riservata al sistema" : "Reserved chord";
    case Err::Conflict: return it ? "Conflitto con altra scorciatoia" : "Shortcut conflict";
    case Err::PrefixConflict: return it ? "Prefisso di una sequenza esistente" : "Prefix of an existing sequence";
    case Err::BareKeyNotAllowed: return it ? "Tasto singolo non ammesso in questo contesto" : "Bare key not allowed in this context";
    case Err::PhysicalOutputForbidden: return it ? "Uscita fisica vietata (demo)" : "Physical output forbidden (demo)";
    case Err::DecodeError: return it ? "Dati scorciatoie non validi" : "Invalid keymap data";
    case Err::NothingToUndo: return it ? "Niente da annullare" : "Nothing to undo";
    case Err::NothingToRedo: return it ? "Niente da ripetere" : "Nothing to redo";
    case Err::NotBound: return it ? "Nessuna scorciatoia assegnata" : "Not bound";
  }
  return "?";
}
std::string conflictKindName(ConflictKind k, Lang lang) {
  bool it = lang == Lang::It;
  switch (k) {
    case ConflictKind::Exact: return it ? "esatto" : "exact";
    case ConflictKind::Shadow: return it ? "ombra (contesto specifico)" : "shadow (specific context)";
    case ConflictKind::Prefix: return it ? "prefisso sequenza" : "sequence prefix";
  }
  return "?";
}

// --- Registry ---------------------------------------------------------------

const ActionDef* Registry::findAction(const std::string& id) const {
  for (const auto& a : actions_) if (a.id == id) return &a;
  return nullptr;
}
std::vector<Binding> Registry::bindingsFor(const std::string& id) const {
  std::vector<Binding> out;
  for (const auto& b : bindings_) if (b.actionId == id) out.push_back(b);
  return out;
}
std::string Registry::label(const std::string& id, Lang lang) const {
  const ActionDef* a = findAction(id);
  if (!a) return id;
  return lang == Lang::It ? a->labelIt : a->labelEn;
}
bool Registry::macroInvocable(const std::string& id) const {
  const ActionDef* a = findAction(id);
  return a && a->macroSafe && !isPhysicalOutputActionId(id);
}
std::vector<const ActionDef*> Registry::search(const std::string& query, Lang lang) const {
  std::string q = lower(trim(query));
  std::vector<const ActionDef*> out;
  for (const auto& a : actions_) {
    if (q.empty() || contains(lower(a.id), q) ||
        contains(lower(lang == Lang::It ? a.labelIt : a.labelEn), q) ||
        contains(lower(a.labelEn), q) || contains(lower(a.labelIt), q))
      out.push_back(&a);
  }
  return out;
}
void Registry::pushHistory() {
  undoStack_.push_back(bindings_);
  if (undoStack_.size() > 50) undoStack_.erase(undoStack_.begin());
  redoStack_.clear();
}
bool Registry::undo() {
  if (undoStack_.empty()) return false;
  redoStack_.push_back(bindings_);
  bindings_ = undoStack_.back();
  undoStack_.pop_back();
  return true;
}
bool Registry::redo() {
  if (redoStack_.empty()) return false;
  undoStack_.push_back(bindings_);
  bindings_ = redoStack_.back();
  redoStack_.pop_back();
  return true;
}

Result Registry::validateBinding(const ActionDef& def, const Sequence& seq,
                                 const std::string& ignoreActionId) const {
  for (const Chord& c : seq.chords)
    if (isReservedChord(c))
      return {Err::ReservedChord, formatChord(c)};
  // Bare printable keys would swallow typing: only in workspace contexts.
  const Chord& first = seq.chords.front();
  bool bare = first.mods == 0 ||
              (first.mods == mod::Shift && first.key.size() == 1);
  if (bare && !isBareSafeKey(first.key) &&
      (def.context == Context::Global || def.context == Context::TextInput ||
       def.context == Context::Dialog))
    return {Err::BareKeyNotAllowed, formatSequence(seq)};
  for (const Binding& b : bindings_) {
    if (!b.enabled || b.actionId == ignoreActionId) continue;
    const ActionDef* other = findAction(b.actionId);
    if (!other) continue;
    if (!contextOverlaps(def.context, other->context) ||
        !workspaceOverlaps(def.workspace, other->workspace))
      continue;
    if (b.sequence == seq) {
      bool exact = def.context == other->context &&
                   def.workspace == other->workspace;
      if (exact) return {Err::Conflict, b.actionId};
      // Specific-context shadowing of a global (or vice versa) is a deliberate
      // override: allowed, reported by conflicts() as Shadow.
    }
    if (isPrefixOf(seq, b.sequence) || isPrefixOf(b.sequence, seq))
      return {Err::PrefixConflict, b.actionId};
  }
  Result r;
  // Ctrl+Alt on IT layout is AltGr: warn, don't block.
  for (const Chord& c : seq.chords)
    if ((c.mods & mod::Ctrl) && (c.mods & mod::Alt))
      r.detail = "Ctrl+Alt = AltGr su layout IT: verificare";
  return r;
}

Result Registry::registerAction(const ActionDef& def, const std::string& defaultSeq) {
  if (!isValidActionId(def.id)) return {Err::InvalidId, def.id};
  if (isPhysicalOutputActionId(def.id))
    return {Err::PhysicalOutputForbidden, def.id};
  if (def.labelEn.empty() || def.labelIt.empty())
    return {Err::MissingLabel, def.id};
  if (findAction(def.id)) return {Err::DuplicateAction, def.id};
  std::optional<Sequence> seq;
  if (!defaultSeq.empty()) {
    std::string why;
    seq = parseSequence(defaultSeq, &why);
    if (!seq) return {Err::InvalidChord, why};
    Result v = validateBinding(def, *seq, def.id);
    if (!v.ok()) return v;
  }
  actions_.push_back(def);
  if (seq) bindings_.push_back({def.id, *seq, true, true});
  return {};
}

Result Registry::addBinding(const std::string& actionId, const std::string& seqText) {
  const ActionDef* def = findAction(actionId);
  if (!def) return {Err::UnknownAction, actionId};
  if (!def->remappable) return {Err::NotRemappable, actionId};
  std::string why;
  auto seq = parseSequence(seqText, &why);
  if (!seq) return {Err::InvalidChord, why};
  for (const Binding& b : bindingsFor(actionId))
    if (b.sequence == *seq) return {Err::Conflict, actionId + " (already bound)"};
  Result v = validateBinding(*def, *seq, actionId);
  if (!v.ok()) return v;
  pushHistory();
  bindings_.push_back({actionId, *seq, false, true});
  return v;
}

Result Registry::remap(const std::string& actionId, const std::string& seqText) {
  const ActionDef* def = findAction(actionId);
  if (!def) return {Err::UnknownAction, actionId};
  if (!def->remappable) return {Err::NotRemappable, actionId};
  std::string why;
  auto seq = parseSequence(seqText, &why);
  if (!seq) return {Err::InvalidChord, why};
  Result v = validateBinding(*def, *seq, actionId);
  if (!v.ok()) return v;
  pushHistory();
  std::erase_if(bindings_, [&](const Binding& b) { return b.actionId == actionId; });
  bindings_.push_back({actionId, *seq, false, true});
  return v;
}

Result Registry::unbind(const std::string& actionId) {
  const ActionDef* def = findAction(actionId);
  if (!def) return {Err::UnknownAction, actionId};
  if (!def->remappable) return {Err::NotRemappable, actionId};
  if (bindingsFor(actionId).empty()) return {Err::NotBound, actionId};
  pushHistory();
  std::erase_if(bindings_, [&](const Binding& b) { return b.actionId == actionId; });
  return {};
}

Result Registry::resetToDefault(const std::string& actionId) {
  // Defaults are the isDefault bindings captured at seed/register time; after
  // a remap they are gone, so reset relies on the seeded catalogue snapshot
  // rebuilt by seedDefaults into a scratch registry.
  if (!findAction(actionId)) return {Err::UnknownAction, actionId};
  Registry scratch;
  scratch.seedDefaults();
  auto defs = scratch.bindingsFor(actionId);
  if (defs.empty() && !scratch.findAction(actionId))
    return {Err::NotBound, actionId};
  pushHistory();
  std::erase_if(bindings_, [&](const Binding& b) { return b.actionId == actionId; });
  for (const Binding& b : defs) bindings_.push_back(b);
  return {};
}
void Registry::resetAll() {
  pushHistory();
  Registry scratch;
  scratch.seedDefaults();
  // Keep only defaults for actions this registry actually has.
  bindings_.clear();
  for (const Binding& b : scratch.bindings_)
    if (findAction(b.actionId)) bindings_.push_back(b);
}
void Registry::clear() {
  actions_.clear(); bindings_.clear(); undoStack_.clear(); redoStack_.clear();
}

std::optional<std::string> Registry::lookup(const Sequence& seq, Context active,
                                            const std::string& workspace) const {
  const Binding* best = nullptr;
  int bestScore = -1;
  for (const Binding& b : bindings_) {
    if (!b.enabled || !(b.sequence == seq)) continue;
    const ActionDef* a = findAction(b.actionId);
    if (!a) continue;
    if (!(a->context == active || a->context == Context::Global)) continue;
    if (!(a->workspace.empty() || a->workspace == workspace)) continue;
    int score = (a->context == active ? 2 : 0) +
                (!a->workspace.empty() && a->workspace == workspace ? 1 : 0);
    if (score > bestScore) { bestScore = score; best = &b; }
  }
  if (!best) return std::nullopt;
  return best->actionId;
}
std::optional<std::string> Registry::lookupText(const std::string& seqText,
                                                Context active,
                                                const std::string& workspace) const {
  auto seq = parseSequence(seqText);
  if (!seq) return std::nullopt;
  return lookup(*seq, active, workspace);
}
std::vector<std::string> Registry::lookupPrefix(const Sequence& prefix, Context active,
                                                const std::string& workspace) const {
  std::vector<std::string> out;
  std::set<std::string> seen;
  for (const Binding& b : bindings_) {
    if (!b.enabled || !isPrefixOf(prefix, b.sequence)) continue;
    const ActionDef* a = findAction(b.actionId);
    if (!a) continue;
    if (!(a->context == active || a->context == Context::Global)) continue;
    if (!(a->workspace.empty() || a->workspace == workspace)) continue;
    if (seen.insert(b.actionId).second) out.push_back(b.actionId);
  }
  return out;
}

std::vector<Conflict> Registry::conflicts() const {
  std::vector<Conflict> out;
  for (size_t i = 0; i < bindings_.size(); ++i)
    for (size_t j = i + 1; j < bindings_.size(); ++j) {
      const Binding& a = bindings_[i];
      const Binding& b = bindings_[j];
      if (!a.enabled || !b.enabled || a.actionId == b.actionId) continue;
      const ActionDef* da = findAction(a.actionId);
      const ActionDef* db = findAction(b.actionId);
      if (!da || !db) continue;
      if (!contextOverlaps(da->context, db->context) ||
          !workspaceOverlaps(da->workspace, db->workspace))
        continue;
      if (a.sequence == b.sequence) {
        bool exact = da->context == db->context && da->workspace == db->workspace;
        out.push_back({exact ? ConflictKind::Exact : ConflictKind::Shadow,
                       a.actionId, b.actionId, a.sequence});
      } else if (isPrefixOf(a.sequence, b.sequence)) {
        out.push_back({ConflictKind::Prefix, a.actionId, b.actionId, a.sequence});
      } else if (isPrefixOf(b.sequence, a.sequence)) {
        out.push_back({ConflictKind::Prefix, b.actionId, a.actionId, b.sequence});
      }
    }
  return out;
}

std::vector<Issue> Registry::validateAll() const {
  std::vector<Issue> out;
  for (const ActionDef& a : actions_) {
    if (a.labelEn.empty() || a.labelIt.empty())
      out.push_back({"missing_label", a.id, ""});
    if (isPhysicalOutputActionId(a.id))
      out.push_back({"physical_output", a.id, ""});
    if (bindingsFor(a.id).empty())
      out.push_back({"unbound", a.id, ""});
  }
  for (const Binding& b : bindings_) {
    for (const Chord& c : b.sequence.chords)
      if (isReservedChord(c))
        out.push_back({"reserved_bound", b.actionId, formatChord(c)});
  }
  for (const Conflict& c : conflicts())
    if (c.kind != ConflictKind::Shadow)
      out.push_back({"conflict", c.actionA, c.actionB});
  return out;
}

// Persistence ----------------------------------------------------------------
std::string Registry::encode() const {
  std::string body = "LUMEN-KEYMAP\t1\n";
  std::set<std::string> bound;
  for (const Binding& b : bindings_) {
    bound.insert(b.actionId);
    body += "B\t" + b.actionId + "\t" + formatSequence(b.sequence) + "\t" +
            (b.enabled ? "1" : "0") + "\t" + (b.isDefault ? "1" : "0") + "\n";
  }
  for (const ActionDef& a : actions_)
    if (!bound.count(a.id)) body += "B\t" + a.id + "\t-\t0\t0\n";
  return body + "C\t" + hex8(fnv1a(body)) + "\n";
}

Result Registry::decode(const std::string& text) {
  std::vector<std::string> lines = split(text, '\n');
  if (lines.empty() || trim(lines[0]) != "LUMEN-KEYMAP\t1")
    return {Err::DecodeError, "bad header/version"};
  // Verify checksum when present (over everything before the C line).
  std::string body;
  bool sawChecksum = false;
  for (size_t i = 0; i < lines.size(); ++i) {
    std::string line = trim(lines[i]);
    if (line.rfind("C\t", 0) == 0) {
      if (line.substr(2) != hex8(fnv1a(body)))
        return {Err::DecodeError, "checksum mismatch"};
      sawChecksum = true;
      break;
    }
    if (!line.empty()) body += lines[i] + "\n";
  }
  (void)sawChecksum;
  std::vector<Binding> next;
  for (size_t i = 1; i < lines.size(); ++i) {
    std::string line = trim(lines[i]);
    if (line.empty() || line.rfind("C\t", 0) == 0) continue;
    std::vector<std::string> f = split(line, '\t');
    if (f.size() != 5 || f[0] != "B")
      return {Err::DecodeError, "bad line: " + line};
    const ActionDef* def = findAction(f[1]);
    if (!def) return {Err::DecodeError, "unknown action " + f[1]};
    if (f[2] == "-") continue;  // explicitly unbound
    auto seq = parseSequence(f[2]);
    if (!seq) return {Err::DecodeError, "bad sequence " + f[2]};
    // Validate against the accumulating set, not the live one (atomicity).
    Registry probe;
    probe.actions_ = actions_;
    probe.bindings_ = next;
    Result v = probe.validateBinding(*def, *seq, "");
    if (!v.ok() && v.err != Err::Conflict)
      return {Err::DecodeError, errName(v.err) + ": " + v.detail};
    if (!v.ok()) return {Err::DecodeError, "conflict: " + v.detail};
    next.push_back({f[1], *seq, f[4] == "1", f[3] == "1"});
  }
  pushHistory();
  bindings_ = next;
  return {};
}

// Stats / summary -------------------------------------------------------------
int Registry::sequenceCount() const {
  int n = 0;
  for (const Binding& b : bindings_) if (b.sequence.chords.size() > 1) ++n;
  return n;
}
int Registry::remappedCount() const {
  std::set<std::string> ids;
  for (const Binding& b : bindings_) if (!b.isDefault) ids.insert(b.actionId);
  return static_cast<int>(ids.size());
}
int Registry::macroSafeCount() const {
  int n = 0;
  for (const ActionDef& a : actions_) if (macroInvocable(a.id)) ++n;
  return n;
}
int Registry::unboundCount() const {
  int n = 0;
  for (const ActionDef& a : actions_) if (bindingsFor(a.id).empty()) ++n;
  return n;
}
int Registry::countInContext(Context c) const {
  int n = 0;
  for (const ActionDef& a : actions_) if (a.context == c) ++n;
  return n;
}
std::string Registry::summary(Lang lang) const {
  bool it = lang == Lang::It;
  int exact = 0, shadow = 0;
  for (const Conflict& c : conflicts())
    (c.kind == ConflictKind::Shadow ? shadow : exact)++;
  return std::string(it ? "Scorciatoie: " : "Shortcuts: ") +
         std::to_string(actionCount()) + (it ? " azioni · " : " actions · ") +
         std::to_string(bindingCount()) + (it ? " assegnazioni · " : " bindings · ") +
         std::to_string(sequenceCount()) + (it ? " sequenze · " : " sequences · ") +
         std::to_string(exact) + (it ? " conflitti · " : " conflicts · ") +
         std::to_string(shadow) + (it ? " ombre · " : " shadows · ") +
         std::to_string(remappedCount()) + (it ? " rimappate · " : " remapped · ") +
         std::to_string(macroSafeCount()) +
         (it ? " macro-safe (solo virtuale, nessuna uscita fisica)"
             : " macro-safe (virtual only, no physical output)");
}

// Default catalogue -----------------------------------------------------------
void Registry::seedDefaults() {
  clear();
  using C = Context; using K = Category;
  auto add = [&](const char* id, const char* en, const char* it, C ctx, K cat,
                 const char* seq, bool remappable = true, bool macroSafe = true,
                 const char* ws = "") {
    registerAction({id, en, it, ctx, ws, cat, remappable, macroSafe}, seq);
  };
  add("app.command_palette", "Command palette", "Palette comandi", C::Global, K::Navigation, "Ctrl+Shift+P");
  add("app.settings", "Settings", "Impostazioni", C::Global, K::Navigation, "Ctrl+,");
  add("help.shortcuts", "Keyboard shortcuts", "Scorciatoie tastiera", C::Global, K::Help, "Ctrl+/");
  add("file.save", "Save show", "Salva show", C::Global, K::File, "Ctrl+S");
  add("file.open", "Open show", "Apri show", C::Global, K::File, "Ctrl+O");
  add("file.new", "New show", "Nuovo show", C::Global, K::File, "Ctrl+N");
  add("edit.undo", "Undo", "Annulla", C::Global, K::Editing, "Ctrl+Z");
  add("edit.redo", "Redo", "Ripeti", C::Global, K::Editing, "Ctrl+Shift+Z");
  add("edit.copy", "Copy", "Copia", C::Global, K::Editing, "Ctrl+C");
  add("edit.paste", "Paste", "Incolla", C::Global, K::Editing, "Ctrl+V");
  add("focus.next", "Focus next", "Fuoco successivo", C::Global, K::Focus, "Tab", false);
  add("focus.prev", "Focus previous", "Fuoco precedente", C::Global, K::Focus, "Shift+Tab", false);
  add("dialog.confirm", "Confirm dialog", "Conferma finestra", C::Dialog, K::Focus, "Enter");
  add("dialog.cancel", "Cancel dialog", "Annulla finestra", C::Dialog, K::Focus, "Escape");
  add("live.go", "GO (virtual playback)", "GO (playback virtuale)", C::Live, K::PlaybackVirtual, "Space");
  add("live.back", "Back (virtual playback)", "Indietro (playback virtuale)", C::Live, K::PlaybackVirtual, "Shift+Space");
  add("live.blackout_virtual", "Virtual blackout preview", "Anteprima blackout virtuale", C::Live, K::PlaybackVirtual, "Ctrl+B", true, false);
  add("live.pause_virtual", "Pause virtual playback", "Pausa playback virtuale", C::Live, K::PlaybackVirtual, "Ctrl+Shift+Space");
  add("programmer.clear", "Clear programmer", "Svuota programmer", C::Programmer, K::Editing, "Escape");
  add("programmer.store", "Store cue (virtual)", "Salva cue (virtuale)", C::Programmer, K::Editing, "Ctrl+Enter");
  add("programmer.select_all", "Select all fixtures", "Seleziona tutte le fixture", C::Programmer, K::Editing, "Ctrl+A");
  add("patch.add_fixture", "Add fixture", "Aggiungi fixture", C::Patch, K::Editing, "Ctrl+Shift+A");
  add("patch.auto_address", "Auto address (virtual)", "Indirizzamento auto (virtuale)", C::Patch, K::Editing, "Ctrl+Shift+D");
  add("stage.orbit_reset", "Reset 3D orbit", "Reset orbita 3D", C::Stage3D, K::View, "Ctrl+0");
  add("stage.toggle_beams", "Toggle beam preview", "Mostra/nascondi fasci", C::Stage3D, K::View, "Ctrl+Shift+B");
  add("timeline.play_virtual", "Play timeline (virtual)", "Play timeline (virtuale)", C::Timeline, K::PlaybackVirtual, "Space");
  add("timeline.add_marker", "Add marker", "Aggiungi marcatore", C::Timeline, K::Editing, "M");
  add("view.workspace_live", "Workspace Live", "Workspace Live", C::Global, K::View, "Alt+1");
  add("view.workspace_patch", "Workspace Patch", "Workspace Patch", C::Global, K::View, "Alt+2");
  add("view.workspace_stage", "Workspace Stage 3D", "Workspace Palco 3D", C::Global, K::View, "Alt+3");
  add("view.stage3d_sequence", "Go to Stage 3D (sequence)", "Vai al Palco 3D (sequenza)", C::Global, K::View, "Ctrl+K Ctrl+3");
  add("macro.run_safe", "Run safe macro (virtual)", "Esegui macro sicura (virtuale)", C::Global, K::Macro, "Ctrl+M");
  add("macro.stop_all_virtual", "Stop all virtual macros", "Ferma macro virtuali", C::Global, K::Macro, "Ctrl+Shift+M", true, false);
  add("editor.find", "Find in editor", "Cerca nell'editor", C::Editor, K::Editing, "Ctrl+F");
  add("editor.replace", "Replace in editor", "Sostituisci nell'editor", C::Editor, K::Editing, "Ctrl+H");
  // Secondary binding example: Ctrl+Y also redoes.
  bindings_.push_back({"edit.redo", *parseSequence("Ctrl+Y"), true, true});
}

}  // namespace lumen::keymap
