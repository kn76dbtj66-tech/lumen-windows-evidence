// LUMEN keymap — S02.05 keyboard shortcuts depth (standalone, C++20 stdlib).
// Shortcut registry: actions, chord/sequence parse+format, contexts and
// workspaces, conflict detection, validated user remap with reserved chords,
// IT/EN labels, versioned persistence encode/decode, undo/redo of remaps.
// MACRO-SAFE / DEMO ONLY: physical-output actions (DMX TX, Art-Net/sACN send,
// RDM set, laser fire, output enable...) are refused at registration, so no
// shortcut or macro can ever reach hardware through this registry.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::keymap {

enum class Lang { En, It };
enum class Context { Global, Live, Programmer, Patch, Stage3D, Timeline,
                     Editor, Dialog, TextInput };
enum class Category { Navigation, Editing, PlaybackVirtual, View, File,
                      Help, Focus, Macro };
enum class Err { Ok, InvalidChord, InvalidId, MissingLabel, DuplicateAction,
                 UnknownAction, NotRemappable, ReservedChord, Conflict,
                 PrefixConflict, BareKeyNotAllowed, PhysicalOutputForbidden,
                 DecodeError, NothingToUndo, NothingToRedo, NotBound };
enum class ConflictKind { Exact, Shadow, Prefix };

struct Result {
  Err err = Err::Ok;
  std::string detail;  // human detail / warning (e.g. AltGr note) when ok
  bool ok() const { return err == Err::Ok; }
};

namespace mod {
inline constexpr std::uint8_t Ctrl = 1, Alt = 2, Shift = 4, Meta = 8;
}  // namespace mod

struct Chord {
  std::uint8_t mods = 0;
  std::string key;  // canonical: "A".."Z","0".."9","F1".."F24","Space",...
  bool operator==(const Chord&) const = default;
};
struct Sequence {
  std::vector<Chord> chords;  // 1..3 chords
  bool operator==(const Sequence&) const = default;
  bool empty() const { return chords.empty(); }
};

struct ActionDef {
  std::string id;         // dotted lowercase, e.g. "live.go"
  std::string labelEn;
  std::string labelIt;
  Context context = Context::Global;
  std::string workspace;  // "" = every workspace
  Category category = Category::Navigation;
  bool remappable = true;
  bool macroSafe = true;  // may be invoked from a macro (virtual only)
};
struct Binding {
  std::string actionId;
  Sequence sequence;
  bool isDefault = true;
  bool enabled = true;
  bool operator==(const Binding&) const = default;
};
struct Conflict {
  ConflictKind kind;
  std::string actionA, actionB;
  Sequence sequence;  // shared / prefix sequence
};
struct Issue { std::string code; std::string actionId; std::string detail; };

// --- chord / sequence text -------------------------------------------------
// Accepts "ctrl+shift+p", "Control+Shift+P", "Cmd+K", "Option+F4", "Esc",
// "Return", "PgUp", "Spacebar", punctuation keys ("," "." "/" "-" "=" ...).
// Sequences: chords separated by spaces or '>', max 3: "Ctrl+K Ctrl+S".
std::optional<Chord> parseChord(const std::string& text, std::string* why = nullptr);
std::optional<Sequence> parseSequence(const std::string& text, std::string* why = nullptr);
std::string formatChord(const Chord& c, Lang lang = Lang::En);
std::string formatSequence(const Sequence& s, Lang lang = Lang::En);
bool isReservedChord(const Chord& c);
std::vector<Chord> reservedChords();
bool isPhysicalOutputActionId(const std::string& id);
bool isValidActionId(const std::string& id);
std::string contextName(Context c, Lang lang = Lang::En);
std::string categoryName(Category c, Lang lang = Lang::En);
std::string errName(Err e, Lang lang = Lang::En);
std::string conflictKindName(ConflictKind k, Lang lang = Lang::En);

class Registry {
 public:
  // Register an action with an optional default sequence ("" = unbound).
  // Refuses physical-output ids, duplicates, missing labels, reserved or
  // conflicting defaults.
  Result registerAction(const ActionDef& def, const std::string& defaultSeq = "");
  Result addBinding(const std::string& actionId, const std::string& seqText);
  // User remap: replaces all bindings of the action with one sequence.
  Result remap(const std::string& actionId, const std::string& seqText);
  Result unbind(const std::string& actionId);
  Result resetToDefault(const std::string& actionId);
  void resetAll();
  bool undo();
  bool redo();

  const std::vector<ActionDef>& actions() const { return actions_; }
  const std::vector<Binding>& bindings() const { return bindings_; }
  const ActionDef* findAction(const std::string& id) const;
  std::vector<Binding> bindingsFor(const std::string& id) const;
  std::string label(const std::string& id, Lang lang) const;
  bool macroInvocable(const std::string& id) const;
  std::vector<const ActionDef*> search(const std::string& query, Lang lang) const;

  // Resolve a pressed sequence in an active context/workspace. Precedence:
  // context+workspace > context > workspace > global.
  std::optional<std::string> lookup(const Sequence& seq, Context active,
                                    const std::string& workspace = "") const;
  std::optional<std::string> lookupText(const std::string& seqText, Context active,
                                        const std::string& workspace = "") const;
  // Actions whose sequence starts with `prefix` (pending-sequence UI).
  std::vector<std::string> lookupPrefix(const Sequence& prefix, Context active,
                                        const std::string& workspace = "") const;

  std::vector<Conflict> conflicts() const;
  std::vector<Issue> validateAll() const;

  // Persistence: versioned, checksummed text. decode is atomic: on any error
  // the registry is left untouched.
  std::string encode() const;
  Result decode(const std::string& text);

  // Built-in demo/default catalogue (~30 virtual-only actions, IT/EN).
  void seedDefaults();
  void clear();

  int actionCount() const { return static_cast<int>(actions_.size()); }
  int bindingCount() const { return static_cast<int>(bindings_.size()); }
  int sequenceCount() const;
  int remappedCount() const;
  int macroSafeCount() const;
  int unboundCount() const;
  int countInContext(Context c) const;
  std::string summary(Lang lang = Lang::It) const;

 private:
  Result validateBinding(const ActionDef& def, const Sequence& seq,
                         const std::string& ignoreActionId) const;
  void pushHistory();
  std::vector<ActionDef> actions_;
  std::vector<Binding> bindings_;
  std::vector<std::vector<Binding>> undoStack_, redoStack_;
};

}  // namespace lumen::keymap
