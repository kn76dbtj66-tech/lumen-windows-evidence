#pragma once
// LUMEN media5 — media preset / snapshot system: layer snapshots, preset
// bank with search + undo, morphing between presets, A/B bus crossfade,
// three-way merge and suggest-only recall. State model only: applying a
// preset to a real server/output is the caller's (demo-guarded) job.
#include <optional>
#include <string>
#include <vector>

namespace lumen::media5 {

enum class Ease5 { Linear, Smooth, EaseIn, EaseOut, Hold };
std::string toString(Ease5 e);
std::optional<Ease5> ease5FromString(const std::string& s);
double applyEase5(Ease5 e, double t01);

struct LayerSnapshot {
    std::string layerId;
    std::string assetRef;       // asset:<id> / gen:<kind> / solid:#rrggbb ...
    double opacity = 1, speed = 1, scaleX = 1, scaleY = 1;
    double posX = 0, posY = 0, rotationDeg = 0;
    double red = 1, green = 1, blue = 1;
    int effect = 0; double effectParam1 = 0, effectParam2 = 0;
    std::string blend = "normal";
    bool visible = true, loop = true;
    bool operator==(const LayerSnapshot&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] LayerSnapshot clamped() const;
};

struct MediaPreset {
    std::string id, name, notes;
    std::vector<std::string> tags;
    std::vector<LayerSnapshot> layers;
    double fadeSec = 1.0;
    double energy01 = 0.5;      // operator/AI metadata for suggestion
    bool operator==(const MediaPreset&) const = default;
    [[nodiscard]] const LayerSnapshot* layer(const std::string& layerId) const;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] bool hasTag(const std::string& tag) const;  // case-insens.
};

// Morph a->b at t (eased). Layers matched by id; layers only in a fade
// out, only in b fade in; discrete fields (asset/effect/blend/visible/
// loop) switch at t>=0.5. Result id/name/tags come from b.
MediaPreset morphPresets(const MediaPreset& a, const MediaPreset& b,
                         double t01, Ease5 ease = Ease5::Smooth);

struct PresetDiff { std::string layerId, field, before, after; };
std::vector<PresetDiff> diffPresets(const MediaPreset& a, const MediaPreset& b);

struct MergeResult {
    MediaPreset merged;
    std::vector<std::string> conflicts;  // "layerId.field" both sides changed
};
// Three-way merge per layer/field; conflicting fields keep `ours`.
MergeResult mergePresets(const MediaPreset& base, const MediaPreset& ours,
                         const MediaPreset& theirs);

class PresetBank {
public:
    bool add(MediaPreset p);                    // false: dup id / invalid
    bool update(MediaPreset p);                 // false: unknown id / invalid
    bool remove(const std::string& id);
    bool duplicate(const std::string& id, const std::string& newId,
                   const std::string& newName);
    [[nodiscard]] const MediaPreset* find(const std::string& id) const;
    [[nodiscard]] std::vector<MediaPreset> all() const { return presets_; }
    [[nodiscard]] std::size_t size() const { return presets_.size(); }
    // Case-insensitive substring over name/notes/tags/asset refs; empty = all.
    [[nodiscard]] std::vector<MediaPreset> search(const std::string& text) const;
    [[nodiscard]] std::vector<MediaPreset> byTag(const std::string& tag) const;
    [[nodiscard]] std::vector<std::string> allTags() const;  // sorted, unique
    // Undo/redo over bank mutations (add/update/remove/duplicate).
    bool undo(); bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    [[nodiscard]] std::string serialize() const;
    static std::optional<PresetBank> parse(const std::string& text);
private:
    std::vector<MediaPreset> presets_;
    std::vector<std::vector<MediaPreset>> undo_, redo_;
    void pushHistory();
};

// A/B bus: load presets on either bus, crossfade manually or with a timed
// TAKE (fade duration from the target preset unless overridden).
class ABBus {
public:
    void loadA(MediaPreset p) { a_ = std::move(p); }
    void loadB(MediaPreset p) { b_ = std::move(p); }
    [[nodiscard]] bool hasA() const { return a_.has_value(); }
    [[nodiscard]] bool hasB() const { return b_.has_value(); }
    void setCrossfade(double t01);            // 0 = A, 1 = B (cancels take)
    [[nodiscard]] double crossfade() const { return t_; }
    void swap();                              // buses + t mirrored
    // Start timed take toward the other bus; false when a bus is empty.
    bool take(double fadeSec = -1, Ease5 ease = Ease5::Smooth);
    [[nodiscard]] bool taking() const { return taking_; }
    void tick(double dtSec);
    // Current blended preset; nullopt when both buses empty. With one bus
    // loaded, returns it regardless of t.
    [[nodiscard]] std::optional<MediaPreset> output() const;
private:
    std::optional<MediaPreset> a_, b_;
    double t_ = 0, takeFrom_ = 0, takeTo_ = 1, takeDur_ = 1, takeElapsed_ = 0;
    Ease5 ease_ = Ease5::Smooth;
    bool taking_ = false;
};

// Suggest-only AI hook: score by tag overlap + energy closeness.
struct PresetSuggestion {
    std::optional<MediaPreset> preset;
    double score = 0; std::string rationale;
};
PresetSuggestion suggestPreset(const PresetBank& bank,
                               const std::vector<std::string>& moodTags,
                               double energy01);

} // namespace lumen::media5
