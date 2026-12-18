// LUMEN media2 content library implementation. Metadata only; see header.
#include "lumen/media2/content.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <random>
#include <sstream>

namespace lumen::media2 {
namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}
// Manifest field escaping: \ -> \\, | -> \|, newline -> \n, comma in tags -> \,
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '|') o += "\\|";
        else if (c == '\n') o += "\\n";
        else if (c == ',') o += "\\,";
        else o += c;
    }
    return o;
}
std::vector<std::string> splitEscaped(const std::string& line, char delim) {
    std::vector<std::string> out; std::string cur;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\\' && i + 1 < line.size()) {
            char n = line[++i];
            cur += (n == 'n' ? '\n' : n);
        } else if (c == delim) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}
double toD(const std::string& s, double d = 0) {
    try { return std::stod(s); } catch (...) { return d; }
}
long long toI(const std::string& s, long long d = 0) {
    try { return std::stoll(s); } catch (...) { return d; }
}
} // namespace

std::string toString(MediaKind k) {
    switch (k) {
    case MediaKind::Image: return "image"; case MediaKind::Video: return "video";
    case MediaKind::Audio: return "audio"; case MediaKind::Generative: return "generative";
    case MediaKind::Text: return "text"; case MediaKind::SolidColor: return "solid";
    case MediaKind::LiveInput: return "live"; case MediaKind::Playlist: return "playlist";
    default: return "unknown";
    }
}
std::optional<MediaKind> mediaKindFromString(const std::string& s) {
    std::string v = lower(trim(s));
    for (auto k : {MediaKind::Image, MediaKind::Video, MediaKind::Audio,
                   MediaKind::Generative, MediaKind::Text, MediaKind::SolidColor,
                   MediaKind::LiveInput, MediaKind::Playlist, MediaKind::Unknown})
        if (toString(k) == v) return k;
    return std::nullopt;
}
std::string extensionOf(const std::string& path) {
    std::string base = baseNameOf(path);
    auto p = base.rfind('.');
    return p == std::string::npos ? "" : lower(base.substr(p + 1));
}
std::string baseNameOf(const std::string& path) {
    auto p = path.find_last_of("/\\");
    return p == std::string::npos ? path : path.substr(p + 1);
}
std::string folderOf(const std::string& path) {
    auto p = path.find_last_of("/\\");
    return p == std::string::npos ? "" : path.substr(0, p);
}
MediaKind kindFromExtension(const std::string& path) {
    static const std::map<std::string, MediaKind> m = {
        {"png", MediaKind::Image}, {"jpg", MediaKind::Image}, {"jpeg", MediaKind::Image},
        {"gif", MediaKind::Image}, {"bmp", MediaKind::Image}, {"tga", MediaKind::Image},
        {"webp", MediaKind::Image}, {"tif", MediaKind::Image}, {"tiff", MediaKind::Image},
        {"mp4", MediaKind::Video}, {"mov", MediaKind::Video}, {"mkv", MediaKind::Video},
        {"avi", MediaKind::Video}, {"webm", MediaKind::Video}, {"hap", MediaKind::Video},
        {"dxv", MediaKind::Video}, {"m4v", MediaKind::Video},
        {"wav", MediaKind::Audio}, {"mp3", MediaKind::Audio}, {"flac", MediaKind::Audio},
        {"ogg", MediaKind::Audio}, {"aif", MediaKind::Audio}, {"aiff", MediaKind::Audio},
        {"txt", MediaKind::Text}, {"md", MediaKind::Text}};
    auto it = m.find(extensionOf(path));
    return it == m.end() ? MediaKind::Unknown : it->second;
}
std::string toString(ProxyState s) {
    switch (s) { case ProxyState::Queued: return "queued"; case ProxyState::Ready: return "ready";
    case ProxyState::Failed: return "failed"; case ProxyState::NotNeeded: return "not-needed";
    default: return "none"; }
}
std::string toString(AssetHealth h) {
    switch (h) { case AssetHealth::Missing: return "missing";
    case AssetHealth::Unsupported: return "unsupported";
    case AssetHealth::ZeroDuration: return "zero-duration";
    case AssetHealth::BadResolution: return "bad-resolution";
    case AssetHealth::Duplicate: return "duplicate";
    case AssetHealth::ProxyFailed: return "proxy-failed";
    default: return "ok"; }
}

double MediaAsset::effectiveDuration() const {
    if (durationSec <= 0) return 0;
    double in = std::clamp(inSec, 0.0, durationSec);
    double out = outSec > 0 ? std::clamp(outSec, in, durationSec) : durationSec;
    return std::max(0.0, out - in);
}
std::vector<AssetHealth> MediaAsset::health() const {
    std::vector<AssetHealth> h;
    if (missing) h.push_back(AssetHealth::Missing);
    if (kind == MediaKind::Unknown) h.push_back(AssetHealth::Unsupported);
    if ((kind == MediaKind::Video || kind == MediaKind::Audio) && durationSec <= 0)
        h.push_back(AssetHealth::ZeroDuration);
    if ((kind == MediaKind::Image || kind == MediaKind::Video) && (width <= 0 || height <= 0))
        h.push_back(AssetHealth::BadResolution);
    if (proxy == ProxyState::Failed) h.push_back(AssetHealth::ProxyFailed);
    if (h.empty()) h.push_back(AssetHealth::Ok);
    return h;
}
bool MediaAsset::healthy() const {
    auto h = health();
    return h.size() == 1 && h[0] == AssetHealth::Ok;
}
ledvideo::Pixel MediaAsset::thumbColor() const {
    std::uint64_t x = checksum ? checksum : 1469598103934665603ull;
    for (char c : id + name) { x ^= (unsigned char)c; x *= 1099511628211ull; }
    auto ch = [&](int sh) { return std::uint8_t(64 + ((x >> sh) & 0x7f)); };
    return {ch(0), ch(8), ch(16), 255};
}

std::vector<std::string> normalizeAsset(MediaAsset& a) {
    std::vector<std::string> problems;
    a.id = trim(a.id); a.name = trim(a.name); a.path = trim(a.path);
    if (a.id.empty()) problems.push_back("empty id");
    if (a.name.empty() && !a.path.empty()) a.name = baseNameOf(a.path);
    if (a.name.empty()) { a.name = a.id; problems.push_back("empty name"); }
    if (a.kind == MediaKind::Unknown && !a.path.empty()) a.kind = kindFromExtension(a.path);
    if (a.rating < 0 || a.rating > 5) { problems.push_back("rating clamped"); a.rating = std::clamp(a.rating, 0, 5); }
    if (a.width < 0) a.width = 0;
    if (a.height < 0) a.height = 0;
    if (a.durationSec < 0) { problems.push_back("negative duration"); a.durationSec = 0; }
    a.inSec = std::clamp(a.inSec, 0.0, std::max(0.0, a.durationSec));
    if (a.outSec > 0 && a.outSec <= a.inSec) { problems.push_back("out<=in, trim cleared"); a.outSec = 0; }
    std::set<std::string> cleanTags;
    for (auto& t : a.tags) { std::string v = lower(trim(t)); if (!v.empty()) cleanTags.insert(v); }
    a.tags = cleanTags;
    while (!a.folder.empty() && a.folder.back() == '/') a.folder.pop_back();
    while (!a.folder.empty() && a.folder.front() == '/') a.folder.erase(a.folder.begin());
    return problems;
}

bool ContentFilter::matches(const MediaAsset& a) const {
    if (!kinds.empty() && !kinds.count(a.kind)) return false;
    if (a.rating < minRating) return false;
    if (minDuration >= 0 && a.effectiveDuration() < minDuration) return false;
    if (maxDuration >= 0 && a.effectiveDuration() > maxDuration) return false;
    if (a.width < minWidth || a.height < minHeight) return false;
    if (!colorLabel.empty() && lower(a.colorLabel) != lower(colorLabel)) return false;
    if (onlyMissing && !a.missing) return false;
    if (onlyHealthy && !a.healthy()) return false;
    if (!folderPrefix.empty()) {
        std::string f = folderPrefix;
        while (!f.empty() && f.back() == '/') f.pop_back();
        if (a.folder != f && a.folder.rfind(f + "/", 0) != 0) return false;
    }
    for (auto& t : tagsAll) if (!a.tags.count(lower(t))) return false;
    if (!tagsAny.empty()) {
        bool any = false;
        for (auto& t : tagsAny) if (a.tags.count(lower(t))) any = true;
        if (!any) return false;
    }
    if (!text.empty()) {
        std::string hay = lower(a.name + " " + a.path + " " + a.notes + " " + a.id);
        for (auto& t : a.tags) hay += " " + t;
        if (hay.find(lower(text)) == std::string::npos) return false;
    }
    return true;
}

std::vector<std::string> Playlist::playOrder() const {
    std::vector<std::string> out = assetIds;
    if (shuffle && out.size() > 1) {
        std::mt19937_64 rng(shuffleSeed ? shuffleSeed : 1);
        std::shuffle(out.begin(), out.end(), rng);
    }
    return out;
}
double Playlist::totalDuration(const std::map<std::string, MediaAsset>& lib) const {
    double total = 0;
    for (auto& id : assetIds) {
        auto it = lib.find(id);
        if (it != lib.end()) total += it->second.effectiveDuration();
    }
    return total;
}

bool ContentLibrary::add(MediaAsset asset, std::string* error) {
    auto problems = normalizeAsset(asset);
    if (asset.id.empty()) { if (error) *error = "empty id"; return false; }
    if (assets_.count(asset.id)) { if (error) *error = "duplicate id: " + asset.id; return false; }
    (void)problems;
    assets_.emplace(asset.id, std::move(asset));
    return true;
}
bool ContentLibrary::update(const MediaAsset& asset, std::string* error) {
    if (!assets_.count(asset.id)) { if (error) *error = "unknown id: " + asset.id; return false; }
    MediaAsset copy = asset; normalizeAsset(copy);
    assets_[copy.id] = std::move(copy);
    return true;
}
bool ContentLibrary::remove(const std::string& id) {
    if (!assets_.erase(id)) return false;
    for (auto& [pid, p] : playlists_)
        p.assetIds.erase(std::remove(p.assetIds.begin(), p.assetIds.end(), id), p.assetIds.end());
    return true;
}
const MediaAsset* ContentLibrary::find(const std::string& id) const {
    auto it = assets_.find(id); return it == assets_.end() ? nullptr : &it->second;
}
MediaAsset* ContentLibrary::find(const std::string& id) {
    auto it = assets_.find(id); return it == assets_.end() ? nullptr : &it->second;
}
std::vector<const MediaAsset*> ContentLibrary::query(const ContentFilter& f,
                                                     SortKey sort, bool ascending) const {
    std::vector<const MediaAsset*> out;
    for (auto& [id, a] : assets_) if (f.matches(a)) out.push_back(&a);
    auto key = [&](const MediaAsset* a) -> double {
        switch (sort) {
        case SortKey::Added: return double(a->addedAtUs);
        case SortKey::Duration: return a->effectiveDuration();
        case SortKey::Size: return double(a->fileSizeBytes);
        case SortKey::Rating: return a->rating;
        case SortKey::PlayCount: return double(a->playCount);
        case SortKey::Resolution: return double(a->width) * a->height;
        default: return 0;
        }
    };
    std::sort(out.begin(), out.end(), [&](const MediaAsset* x, const MediaAsset* y) {
        if (sort == SortKey::Name) {
            int c = lower(x->name).compare(lower(y->name));
            if (c != 0) return ascending ? c < 0 : c > 0;
        } else if (key(x) != key(y)) return ascending ? key(x) < key(y) : key(x) > key(y);
        return x->id < y->id; // stable tie-break
    });
    return out;
}
std::vector<std::string> ContentLibrary::folders() const {
    std::set<std::string> out;
    for (auto& [id, a] : assets_) {
        std::string f = a.folder;
        while (!f.empty()) { out.insert(f); auto p = f.rfind('/'); f = p == std::string::npos ? "" : f.substr(0, p); }
    }
    return {out.begin(), out.end()};
}
std::vector<std::string> ContentLibrary::allTags() const {
    std::set<std::string> out;
    for (auto& [id, a] : assets_) out.insert(a.tags.begin(), a.tags.end());
    return {out.begin(), out.end()};
}
std::vector<std::vector<std::string>> ContentLibrary::duplicateGroups() const {
    std::map<std::string, std::vector<std::string>> byKey;
    for (auto& [id, a] : assets_) {
        if (a.checksum) byKey["sum:" + std::to_string(a.checksum)].push_back(id);
        if (!a.path.empty()) byKey["path:" + lower(a.path)].push_back(id);
    }
    std::vector<std::vector<std::string>> out;
    std::set<std::vector<std::string>> seen;
    for (auto& [k, v] : byKey) if (v.size() >= 2) {
        auto s = v; std::sort(s.begin(), s.end());
        s.erase(std::unique(s.begin(), s.end()), s.end());
        if (s.size() >= 2 && seen.insert(s).second) out.push_back(s);
    }
    return out;
}
std::size_t ContentLibrary::batchTag(const std::vector<std::string>& ids, const std::string& tag, bool add) {
    std::string t = lower(trim(tag)); if (t.empty()) return 0;
    std::size_t n = 0;
    for (auto& id : ids) if (auto* a = find(id)) {
        bool changed = add ? a->tags.insert(t).second : a->tags.erase(t) > 0;
        if (changed) ++n;
    }
    return n;
}
std::size_t ContentLibrary::batchSetFolder(const std::vector<std::string>& ids, const std::string& folder) {
    std::size_t n = 0;
    for (auto& id : ids) if (auto* a = find(id)) { a->folder = folder; normalizeAsset(*a); ++n; }
    return n;
}
std::size_t ContentLibrary::batchSetRating(const std::vector<std::string>& ids, int rating) {
    std::size_t n = 0;
    for (auto& id : ids) if (auto* a = find(id)) { a->rating = std::clamp(rating, 0, 5); ++n; }
    return n;
}
std::size_t ContentLibrary::renamePrefix(const std::vector<std::string>& ids, const std::string& prefix) {
    std::size_t n = 0;
    for (auto& id : ids) if (auto* a = find(id)) { a->name = prefix + a->name; ++n; }
    return n;
}
std::vector<std::string> ContentLibrary::relink(const std::vector<std::string>& candidatePaths) {
    std::map<std::string, std::string> byBase;
    for (auto& p : candidatePaths) byBase.emplace(lower(baseNameOf(p)), p);
    std::vector<std::string> done;
    for (auto& [id, a] : assets_) if (a.missing) {
        auto it = byBase.find(lower(baseNameOf(a.path)));
        if (it != byBase.end()) { a.path = it->second; a.missing = false; done.push_back(id); }
    }
    return done;
}
void ContentLibrary::markMissing(const std::string& id, bool missing) {
    if (auto* a = find(id)) a->missing = missing;
}
void ContentLibrary::recordPlay(const std::string& id) {
    if (auto* a = find(id)) ++a->playCount;
}
LibraryStats ContentLibrary::stats() const {
    LibraryStats s; s.total = assets_.size();
    for (auto& [id, a] : assets_) {
        ++s.byKind[a.kind]; s.totalBytes += a.fileSizeBytes;
        s.totalDurationSec += a.effectiveDuration();
        if (a.missing) ++s.missing;
    }
    std::set<std::string> dup;
    for (auto& g : duplicateGroups()) dup.insert(g.begin(), g.end());
    s.duplicates = dup.size();
    s.folders = folders().size(); s.tags = allTags().size();
    s.playlists = playlists_.size(); s.smartCollections = smart_.size();
    return s;
}
bool ContentLibrary::addPlaylist(Playlist p, std::string* error) {
    p.id = trim(p.id);
    if (p.id.empty()) { if (error) *error = "empty playlist id"; return false; }
    if (playlists_.count(p.id)) { if (error) *error = "duplicate playlist: " + p.id; return false; }
    playlists_.emplace(p.id, std::move(p)); return true;
}
bool ContentLibrary::removePlaylist(const std::string& id) { return playlists_.erase(id) > 0; }
const Playlist* ContentLibrary::playlist(const std::string& id) const {
    auto it = playlists_.find(id); return it == playlists_.end() ? nullptr : &it->second;
}
bool ContentLibrary::playlistAppend(const std::string& pid, const std::string& assetId) {
    auto it = playlists_.find(pid);
    if (it == playlists_.end() || !assets_.count(assetId)) return false;
    it->second.assetIds.push_back(assetId); return true;
}
bool ContentLibrary::playlistMove(const std::string& pid, std::size_t from, std::size_t to) {
    auto it = playlists_.find(pid);
    if (it == playlists_.end()) return false;
    auto& v = it->second.assetIds;
    if (from >= v.size() || to >= v.size() || from == to) return from < v.size() && to < v.size();
    std::string item = v[from];
    v.erase(v.begin() + long(from));
    v.insert(v.begin() + long(to), item);
    return true;
}
bool ContentLibrary::addSmartCollection(SmartCollection sc, std::string* error) {
    sc.id = trim(sc.id);
    if (sc.id.empty() || smart_.count(sc.id)) {
        if (error) *error = sc.id.empty() ? "empty id" : "duplicate smart collection";
        return false;
    }
    smart_.emplace(sc.id, std::move(sc)); return true;
}
std::vector<const MediaAsset*> ContentLibrary::smartQuery(const std::string& id) const {
    auto it = smart_.find(id);
    return it == smart_.end() ? std::vector<const MediaAsset*>{} : query(it->second.filter);
}
void ContentLibrary::clear() { assets_.clear(); playlists_.clear(); smart_.clear(); }

std::string ContentLibrary::exportManifest() const {
    std::ostringstream o;
    o << "LUMEN-MEDIA2-MANIFEST 1\n";
    for (auto& [id, a] : assets_) {
        o << "asset|" << esc(a.id) << '|' << esc(a.name) << '|' << esc(a.path) << '|'
          << toString(a.kind) << '|' << a.width << '|' << a.height << '|'
          << a.durationSec << '|' << a.fps << '|' << esc(a.codec) << '|'
          << a.fileSizeBytes << '|' << a.checksum << '|' << esc(a.folder) << '|';
        bool first = true;
        for (auto& t : a.tags) { if (!first) o << ','; first = false; o << esc(t); }
        o << '|' << a.rating << '|' << esc(a.colorLabel) << '|' << a.inSec << '|'
          << a.outSec << '|' << (a.loop ? 1 : 0) << '|' << (a.missing ? 1 : 0) << '|'
          << toString(a.proxy) << '|' << a.addedAtUs << '|' << a.playCount << '|'
          << esc(a.notes) << '|' << esc(a.shaderName) << '|' << esc(a.shaderParams)
          << '|' << int(a.solid.r) << ',' << int(a.solid.g) << ',' << int(a.solid.b)
          << '|' << esc(a.text) << '\n';
    }
    for (auto& [id, p] : playlists_) {
        o << "playlist|" << esc(p.id) << '|' << esc(p.name) << '|' << (p.loop ? 1 : 0)
          << '|' << (p.shuffle ? 1 : 0) << '|' << p.shuffleSeed << '|' << p.crossfadeSec << '|';
        bool first = true;
        for (auto& a : p.assetIds) { if (!first) o << ','; first = false; o << esc(a); }
        o << '\n';
    }
    return o.str();
}
int ContentLibrary::importManifest(const std::string& text, std::string* error, int* skipped) {
    std::istringstream in(text); std::string line;
    if (!std::getline(in, line) || line.rfind("LUMEN-MEDIA2-MANIFEST", 0) != 0) {
        if (error) *error = "bad manifest header";
        return -1;
    }
    int imported = 0, skip = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto f = splitEscaped(line, '|');
        if (f[0] == "asset" && f.size() >= 28) {
            MediaAsset a;
            a.id = f[1]; a.name = f[2]; a.path = f[3];
            a.kind = mediaKindFromString(f[4]).value_or(MediaKind::Unknown);
            a.width = int(toI(f[5])); a.height = int(toI(f[6]));
            a.durationSec = toD(f[7]); a.fps = toD(f[8]); a.codec = f[9];
            a.fileSizeBytes = toI(f[10]); try { a.checksum = std::stoull(f[11]); } catch (...) { a.checksum = 0; }
            a.folder = f[12];
            if (!f[13].empty()) for (auto& t : splitEscaped(f[13], ',')) a.tags.insert(t);
            a.rating = int(toI(f[14])); a.colorLabel = f[15];
            a.inSec = toD(f[16]); a.outSec = toD(f[17]);
            a.loop = f[18] == "1"; a.missing = f[19] == "1";
            a.proxy = f[20] == "ready" ? ProxyState::Ready : f[20] == "queued" ? ProxyState::Queued
                    : f[20] == "failed" ? ProxyState::Failed
                    : f[20] == "not-needed" ? ProxyState::NotNeeded : ProxyState::None;
            a.addedAtUs = toI(f[21]); a.playCount = std::uint64_t(toI(f[22]));
            a.notes = f[23]; a.shaderName = f[24]; a.shaderParams = f[25];
            auto rgb = splitEscaped(f[26], ',');
            if (rgb.size() == 3) a.solid = {std::uint8_t(toI(rgb[0])), std::uint8_t(toI(rgb[1])),
                                            std::uint8_t(toI(rgb[2])), 255};
            a.text = f[27];
            if (add(a)) ++imported; else ++skip;
        } else if (f[0] == "playlist" && f.size() >= 8) {
            Playlist p; p.id = f[1]; p.name = f[2]; p.loop = f[3] == "1";
            p.shuffle = f[4] == "1"; try { p.shuffleSeed = std::stoull(f[5]); } catch (...) { p.shuffleSeed = 1; }
            p.crossfadeSec = toD(f[6], 0.5);
            if (!f[7].empty()) p.assetIds = splitEscaped(f[7], ',');
            if (addPlaylist(p)) ++imported; else ++skip;
        } else ++skip;
    }
    if (skipped) *skipped = skip;
    return imported;
}

} // namespace lumen::media2
