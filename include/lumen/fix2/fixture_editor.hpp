#pragma once
// Fixture type editor model: a whole FixtureDefinition under edit.
// Identity/physical/categories/links, channel CRUD with referential
// integrity (mode slots, fine aliases rewritten on rename/remove), mode
// CRUD, multi-select batch edits, sub-editor commit (channel functions /
// mode slots as one undoable checkpoint), whole-definition validation,
// diff vs. the opened original, auto-fix, deterministic AI suggestions,
// templates/presets, universal-JSON import/export. Undo/redo throughout.
// Demo mode only: definitions are data, never physical output.
#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "lumen/fix2/channel_function_editor.hpp"
#include "lumen/fix2/common.hpp"
#include "lumen/fix2/mode_editor.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix2 {

enum class RemoveChannelPolicy {
    NullSlots,    // mode slots referencing the channel become empty (footprint kept)
    CompactSlots, // those slots are removed (footprint shrinks)
};

struct FixtureStats {
    std::size_t channels = 0, coarseChannels = 0, fineChannels = 0;
    std::size_t modes = 0, functions = 0;
    int minFootprint = 0, maxFootprint = 0;
    std::vector<std::string> distinctAttributes;
    double averageFunctionCoveragePercent = 0.0; // over coarse channels with functions
};

class FixtureEditor {
public:
    explicit FixtureEditor(FixtureDefinition definition);

    [[nodiscard]] const FixtureDefinition& definition() const { return def_; }
    [[nodiscard]] const FixtureDefinition& original() const { return original_; }
    [[nodiscard]] bool dirty() const { return dirty_; }
    void markSaved(); // original := current, dirty := false

    // Generic undoable edit (also the AI-apply path).
    bool apply(const std::string& label, const std::function<void(FixtureDefinition&)>& fn);

    // ---- identity / metadata ----
    bool setIdentity(const std::string& manufacturer, const std::string& model,
                     const std::string& shortName, std::string* error = nullptr);
    bool setCategories(std::vector<std::string> categories); // trimmed, deduped
    bool addCategory(const std::string& category);
    bool removeCategory(const std::string& category);
    void setComment(const std::string& comment);
    bool setLink(const std::string& kind, const std::string& url, std::string* error = nullptr);
    bool removeLink(const std::string& kind);
    bool setPhysical(const fixtures::Physical& physical, std::string* error = nullptr);
    void setProvenance(const fixtures::Provenance& provenance);

    // ---- channels ----
    // Attribute auto-derived from the primary function when left empty.
    bool addChannel(Channel channel, std::string* error = nullptr);
    // Returns the new key ("Pan 2" style) or nullopt. Copy is not added to
    // any mode and fine links are cleared (it starts life independent).
    std::optional<std::string> duplicateChannel(const std::string& key,
                                                const std::string& newKey = "");
    // Rewrites mode slots, fineOf and fineChannelAliases everywhere.
    bool renameChannel(const std::string& oldKey, const std::string& newKey,
                       std::string* error = nullptr);
    // Removing a coarse channel also removes its fine channels. Removing a
    // fine channel updates the coarse channel's aliases/resolution.
    bool removeChannel(const std::string& key,
                       RemoveChannelPolicy policy = RemoveChannelPolicy::NullSlots);
    bool updateChannel(const std::string& key, Channel replacement, std::string* error = nullptr);
    bool setChannelDefaults(const std::string& key, std::optional<int> defaultValue,
                            std::optional<int> highlightValue, bool invert, bool constant,
                            std::string* error = nullptr);
    // Create "<key> fine" (or fineKey), link both ways, bump resolution to
    // 16-bit, and insert it right after the coarse slot in every mode that
    // uses the coarse channel (unless insertIntoModes=false).
    std::optional<std::string> addFineChannel(const std::string& coarseKey,
                                              const std::string& fineKey = "",
                                              bool insertIntoModes = true,
                                              std::string* error = nullptr);

    [[nodiscard]] std::vector<std::string> channelKeys() const; // sorted (map order)
    [[nodiscard]] std::vector<std::string> searchChannels(const std::string& query) const;
    [[nodiscard]] std::vector<std::string> channelsByAttribute(const std::string& attribute) const;
    [[nodiscard]] std::vector<std::string> unusedChannels() const; // in no mode
    [[nodiscard]] std::size_t channelUsageCount(const std::string& key) const; // slots, all modes

    // ---- modes ----
    bool addMode(Mode mode, std::string* error = nullptr); // unique name (+shortName)
    std::optional<std::size_t> duplicateMode(std::size_t index, const std::string& newName = "");
    bool renameMode(std::size_t index, const std::string& name, const std::string& shortName,
                    std::string* error = nullptr);
    bool removeMode(std::size_t index);
    bool moveMode(std::size_t from, std::size_t to);
    bool updateMode(std::size_t index, Mode mode, std::string* error = nullptr);

    // ---- sub-editors: edit a copy, commit as one checkpoint ----
    [[nodiscard]] std::optional<ChannelFunctionEditor> channelFunctionEditor(
        const std::string& key) const;
    bool commitChannelFunctionEditor(const std::string& key, const ChannelFunctionEditor& editor,
                                     std::string* error = nullptr);
    [[nodiscard]] std::optional<ModeEditor> modeEditor(std::size_t index) const;
    bool commitModeEditor(std::size_t index, const ModeEditor& editor,
                          std::string* error = nullptr);

    // ---- selection & batch ----
    void select(const std::string& key, bool on = true);
    void selectAll(const std::string& query = ""); // empty query = every channel
    void clearSelection();
    [[nodiscard]] const std::set<std::string>& selection() const { return selection_; }
    std::size_t batchSetInvert(bool invert);
    std::size_t batchSetDefault(std::optional<int> value); // nullopt clears
    std::size_t batchRemove(RemoveChannelPolicy policy = RemoveChannelPolicy::NullSlots);
    std::vector<std::string> batchDuplicate(); // new keys, selection moves to copies

    // ---- validation / finalize / IO ----
    [[nodiscard]] Issues validate() const;
    [[nodiscard]] bool valid() const { return !hasErrors(validate()); }
    // Definition with attributes recomputed + optics/emitters re-derived,
    // iff validate() has no errors (issues returned via out-param either way).
    [[nodiscard]] std::optional<FixtureDefinition> finalize(Issues* issues = nullptr) const;
    [[nodiscard]] std::optional<std::string> exportJson(std::string* error = nullptr) const;
    static std::optional<FixtureEditor> fromJson(const std::string& text,
                                                 std::string* error = nullptr);
    [[nodiscard]] FixtureStats stats() const;
    // Human-readable change list vs. original() (identity, channels, modes).
    [[nodiscard]] std::vector<std::string> diffSummary() const;

    // ---- repair & AI hooks (local, deterministic, no network) ----
    // One undoable checkpoint: trim identity, dedupe categories, clamp
    // default/highlight, normalize every channel's functions (no gap fill),
    // recompute attributes, trim trailing null mode slots, re-derive optics.
    // Returns the fixes applied; empty (and no checkpoint) when already clean.
    std::vector<std::string> autoFix();
    // Read/suggest hook: missing dimmer/shutter/fine, gaps, unused channels,
    // no modes, missing physical data... Apply paths stay the normal edits.
    [[nodiscard]] std::vector<std::string> suggestImprovements() const;

    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    [[nodiscard]] std::string lastLabel() const { return lastLabel_; }

    // ---- templates & channel presets (original definitions) ----
    static FixtureEditor blank(const std::string& manufacturer, const std::string& model);
    static FixtureEditor dimmer(const std::string& manufacturer, const std::string& model);
    static FixtureEditor rgbPar(const std::string& manufacturer, const std::string& model,
                                bool white = false);
    static FixtureEditor movingHeadSpot(const std::string& manufacturer, const std::string& model);
    static FixtureEditor strobe(const std::string& manufacturer, const std::string& model);
    // "dimmer","pan","tilt","red","green","blue","white","amber","uv",
    // "shutter","strobe","gobo","color-wheel","zoom","focus","iris","frost","prism"
    static std::optional<Channel> channelPreset(const std::string& name);

private:
    void checkpoint(const std::string& label);
    FixtureDefinition def_, original_;
    std::set<std::string> selection_;
    std::vector<FixtureDefinition> undo_, redo_;
    std::string lastLabel_;
    bool dirty_ = false;
    static constexpr std::size_t kMaxUndo = 100;
};

// Convenience: a channel with one function and a derived attribute.
[[nodiscard]] Channel makeChannel(const std::string& key, ChannelFunction fn);

} // namespace lumen::fix2
