#pragma once
// LUMEN media2 — content management for the (virtual/demo) media server.
// Metadata/library logic only: no codec decoding, no file-system scanning of
// user media, no physical output. Assets are records; frames for them are
// deterministic placeholder slates (see server.hpp) until a decoder backend
// is explicitly added and reviewed.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::media2 {

enum class MediaKind { Image, Video, Audio, Generative, Text, SolidColor,
                       LiveInput, Playlist, Unknown };
std::string toString(MediaKind k);
std::optional<MediaKind> mediaKindFromString(const std::string& s);
MediaKind kindFromExtension(const std::string& path); // by suffix, case-insens.
std::string extensionOf(const std::string& path);
std::string baseNameOf(const std::string& path);
std::string folderOf(const std::string& path);

enum class ProxyState { None, Queued, Ready, Failed, NotNeeded };
enum class AssetHealth { Ok, Missing, Unsupported, ZeroDuration, BadResolution,
                         Duplicate, ProxyFailed };
std::string toString(ProxyState s);
std::string toString(AssetHealth h);

struct MediaAsset {
    std::string id;            // stable, unique in library
    std::string name;          // display name
    std::string path;          // uri/path (informational; never opened here)
    MediaKind kind = MediaKind::Unknown;
    int width = 0, height = 0;
    double durationSec = 0;    // 0 for stills
    double fps = 0;
    std::string codec;         // e.g. "hap", "prores", "png" (metadata only)
    std::int64_t fileSizeBytes = 0;
    std::uint64_t checksum = 0; // content hash supplied by importer; 0=unknown
    std::string folder;         // logical folder, "/" separated, "" = root
    std::set<std::string> tags;
    int rating = 0;             // 0..5
    std::string colorLabel;     // "", red/orange/yellow/green/blue/purple/gray
    double inSec = 0, outSec = 0; // trim; outSec<=0 means end of media
    bool loop = true;
    bool missing = false;       // relink needed
    ProxyState proxy = ProxyState::None;
    std::int64_t addedAtUs = 0;
    std::uint64_t playCount = 0;
    std::string notes;
    // Generative assets: shader name + serialized params (see shaders.hpp).
    std::string shaderName, shaderParams;
    ledvideo::Pixel solid{0, 0, 0, 255}; // SolidColor assets
    std::string text;                     // Text assets

    [[nodiscard]] double effectiveDuration() const; // trimmed, >=0
    [[nodiscard]] double aspect() const { return height > 0 ? double(width) / height : 0; }
    [[nodiscard]] bool isStill() const {
        return kind == MediaKind::Image || kind == MediaKind::SolidColor ||
               kind == MediaKind::Text || kind == MediaKind::Generative;
    }
    [[nodiscard]] std::vector<AssetHealth> health() const;
    [[nodiscard]] bool healthy() const;
    // Deterministic thumbnail placeholder colour derived from id+checksum.
    [[nodiscard]] ledvideo::Pixel thumbColor() const;
};

struct ContentFilter {
    std::string text;                    // substring of name/path/notes/tags
    std::set<MediaKind> kinds;           // empty = any
    std::set<std::string> tagsAll;       // must have all
    std::set<std::string> tagsAny;       // must have >=1 (if non-empty)
    std::string folderPrefix;            // "" = any; matches subtree
    int minRating = 0;
    double minDuration = -1, maxDuration = -1; // -1 = unbounded
    int minWidth = 0, minHeight = 0;
    std::string colorLabel;              // "" = any
    bool onlyMissing = false, onlyHealthy = false;
    [[nodiscard]] bool matches(const MediaAsset& a) const;
};

enum class SortKey { Name, Added, Duration, Size, Rating, PlayCount, Resolution };
struct Playlist {
    std::string id, name;
    std::vector<std::string> assetIds; // ordered; duplicates allowed
    bool loop = true, shuffle = false;
    std::uint64_t shuffleSeed = 1;
    double crossfadeSec = 0.5;
    // Deterministic playback order (shuffle = seeded Fisher-Yates copy).
    [[nodiscard]] std::vector<std::string> playOrder() const;
    [[nodiscard]] double totalDuration(const std::map<std::string, MediaAsset>& lib) const;
};

struct LibraryStats {
    std::size_t total = 0, missing = 0, duplicates = 0;
    std::map<MediaKind, std::size_t> byKind;
    std::int64_t totalBytes = 0;
    double totalDurationSec = 0;
    std::size_t folders = 0, tags = 0, playlists = 0, smartCollections = 0;
};

struct SmartCollection { std::string id, name; ContentFilter filter; };

class ContentLibrary {
public:
    // Returns false + error on duplicate id / empty id / invalid rating etc.
    bool add(MediaAsset asset, std::string* error = nullptr);
    bool update(const MediaAsset& asset, std::string* error = nullptr);
    bool remove(const std::string& id); // also strips from playlists
    [[nodiscard]] const MediaAsset* find(const std::string& id) const;
    [[nodiscard]] MediaAsset* find(const std::string& id);
    [[nodiscard]] std::size_t size() const { return assets_.size(); }
    [[nodiscard]] const std::map<std::string, MediaAsset>& assets() const { return assets_; }

    [[nodiscard]] std::vector<const MediaAsset*> query(const ContentFilter& f,
        SortKey sort = SortKey::Name, bool ascending = true) const;
    [[nodiscard]] std::vector<std::string> folders() const;   // sorted, incl. parents
    [[nodiscard]] std::vector<std::string> allTags() const;
    // Groups (size>=2) sharing a non-zero checksum, or same normalized path.
    [[nodiscard]] std::vector<std::vector<std::string>> duplicateGroups() const;
    // Batch ops return number of assets changed.
    std::size_t batchTag(const std::vector<std::string>& ids, const std::string& tag, bool add);
    std::size_t batchSetFolder(const std::vector<std::string>& ids, const std::string& folder);
    std::size_t batchSetRating(const std::vector<std::string>& ids, int rating);
    std::size_t renamePrefix(const std::vector<std::string>& ids, const std::string& prefix);
    // Relink missing assets: candidatePaths matched by basename (case-insens.).
    // Returns relinked ids; clears `missing`, updates path.
    std::vector<std::string> relink(const std::vector<std::string>& candidatePaths);
    void markMissing(const std::string& id, bool missing = true);
    void recordPlay(const std::string& id);
    [[nodiscard]] LibraryStats stats() const;

    bool addPlaylist(Playlist p, std::string* error = nullptr);
    bool removePlaylist(const std::string& id);
    [[nodiscard]] const Playlist* playlist(const std::string& id) const;
    [[nodiscard]] const std::map<std::string, Playlist>& playlists() const { return playlists_; }
    bool playlistAppend(const std::string& playlistId, const std::string& assetId);
    bool playlistMove(const std::string& playlistId, std::size_t from, std::size_t to);

    bool addSmartCollection(SmartCollection sc, std::string* error = nullptr);
    [[nodiscard]] std::vector<const MediaAsset*> smartQuery(const std::string& id) const;

    // Portable text manifest (own format, escaped fields; round-trippable).
    [[nodiscard]] std::string exportManifest() const;
    // Merges; existing ids are skipped (counted). Returns imported count.
    int importManifest(const std::string& text, std::string* error = nullptr,
                       int* skipped = nullptr);
    void clear();
private:
    std::map<std::string, MediaAsset> assets_;
    std::map<std::string, Playlist> playlists_;
    std::map<std::string, SmartCollection> smart_;
};

// Validate + normalize an asset in place (clamp rating/trim, infer kind/name).
// Returns list of problems found (empty = clean); fixes what it safely can.
std::vector<std::string> normalizeAsset(MediaAsset& a);

} // namespace lumen::media2
