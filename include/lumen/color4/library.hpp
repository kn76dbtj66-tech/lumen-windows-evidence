#pragma once
// LUMEN color4 — swatch / colour-preset library: CRUD with folders, tags,
// favourites, search/filter/sort, dedupe, merge, undo/redo and text
// import/export. In-memory model; persistence is via serialize()/parse().
// Demo mode only.
#include "lumen/color/color.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color4 {

using color::Srgb;

struct Swatch {
    std::uint64_t id = 0;      // 0 = unassigned / invalid
    std::string name;
    std::string folder;        // "" = root
    std::string note;
    Srgb color{1, 1, 1};
    double kelvin = 0;         // >0: this swatch is a white at this CCT
    std::vector<std::string> tags;
    bool favorite = false;
    int useCount = 0;
    bool hasTag(const std::string& tag) const; // case-insensitive
};

// Human-readable problems; empty = valid. Checks name, finite colour,
// kelvin range (1000..25000 when set), tag duplicates/empties.
std::vector<std::string> validateSwatch(const Swatch& s);

enum class SwatchSort { Name, FolderThenName, Hue, Lightness, MostUsed, FavoriteFirst, Insertion };
enum class MergePolicy { SkipExisting, RenameIncoming, ReplaceExisting };

struct LibraryStats {
    std::size_t count = 0, favorites = 0, folders = 0, tags = 0, kelvinWhites = 0;
    int totalUses = 0;
    double meanLightness = 0; // Lab L* mean, 0 when empty
};

class SwatchLibrary {
public:
    // Adds a copy; assigns a fresh id. Returns id, or 0 if invalid or a
    // swatch with the same name already exists in the same folder
    // (case-insensitive). Every successful mutation is undoable.
    std::uint64_t add(Swatch swatch);
    bool remove(std::uint64_t id);
    bool rename(std::uint64_t id, const std::string& newName);
    bool setColor(std::uint64_t id, const Srgb& color, double kelvin = 0);
    bool setFolder(std::uint64_t id, const std::string& folder);
    bool setFavorite(std::uint64_t id, bool favorite);
    bool addTag(std::uint64_t id, const std::string& tag);   // false if present
    bool removeTag(std::uint64_t id, const std::string& tag);
    bool recordUse(std::uint64_t id); // useCount++ (not an undo step)
    // Duplicate with " copy" suffix (numbered until unique); 0 if absent.
    std::uint64_t duplicate(std::uint64_t id);

    [[nodiscard]] const Swatch* get(std::uint64_t id) const;
    [[nodiscard]] std::optional<Swatch> findByName(const std::string& name,
                                                   const std::string& folder = "") const;
    [[nodiscard]] const std::vector<Swatch>& all() const { return swatches_; }
    [[nodiscard]] std::size_t size() const { return swatches_.size(); }
    [[nodiscard]] bool empty() const { return swatches_.empty(); }
    void clear();

    // Query: substring over name/folder/note/tags (case-insensitive);
    // empty query = all. Filters combine (AND).
    [[nodiscard]] std::vector<Swatch> search(const std::string& query) const;
    [[nodiscard]] std::vector<Swatch> filter(const std::string& folder = "",
                                             const std::string& tag = "",
                                             bool favoritesOnly = false) const;
    [[nodiscard]] std::vector<std::string> folders() const; // sorted, unique, no ""
    [[nodiscard]] std::vector<std::string> tags() const;    // sorted, unique
    static std::vector<Swatch> sorted(std::vector<Swatch> in, SwatchSort key);
    [[nodiscard]] LibraryStats stats() const;
    // Nearest swatch by CIEDE2000; nullopt when empty.
    [[nodiscard]] std::optional<Swatch> nearest(const Srgb& color,
                                                double* deltaEOut = nullptr) const;

    // Remove near-duplicates (deltaE <= threshold), keeping favourite /
    // most-used / earliest. Returns number removed. One undo step.
    std::size_t dedupe(double deltaEThreshold = 1.0);
    // Merge another library; returns number actually added/replaced.
    std::size_t merge(const SwatchLibrary& other, MergePolicy policy = MergePolicy::SkipExisting);

    bool undo(); bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }

    // Text format "LUMEN-SWATCHES 1", one tab-separated escaped swatch per
    // line. parse() replaces contents only on success; errors collected.
    [[nodiscard]] std::string serialize() const;
    bool parse(const std::string& text, std::vector<std::string>* errors = nullptr);
    [[nodiscard]] std::string exportCssVariables(const std::string& prefix = "swatch") const;
    [[nodiscard]] std::string exportCsv() const;

private:
    std::vector<Swatch> swatches_;
    std::uint64_t nextId_ = 1;
    std::vector<std::vector<Swatch>> undo_, redo_;
    void pushUndo();
    Swatch* findMut(std::uint64_t id);
    bool nameTaken(const std::string& name, const std::string& folder,
                   std::uint64_t exceptId = 0) const;
};

// A small original starter set (whites, primaries, stage looks).
SwatchLibrary starterSwatchLibrary();

} // namespace lumen::color4
