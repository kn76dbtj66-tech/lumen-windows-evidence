// S03.03 asset registry + SHA-256 (Vega). Stdlib only, demo/SIM scope.
#include "lumen/assets/assets.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace lumen::assets {
namespace {

// FIPS 180-4 round constants (cube roots of the first 64 primes).
constexpr std::uint32_t kK[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
    0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
    0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
    0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
    0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
    0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
    0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
    0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

constexpr std::uint32_t rotr(std::uint32_t x, int n) {
    return (x >> n) | (x << (32 - n));
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower((unsigned char)c));
    return out;
}

std::string escapeField(std::string_view s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out += c; break;
        }
    }
    return out;
}

bool unescapeField(std::string_view s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return false;
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            default: return false;
        }
    }
    return true;
}

std::vector<std::string_view> splitTabs(std::string_view line) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            parts.push_back(line.substr(start));
            break;
        }
        parts.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return parts;
}

bool parseU64(std::string_view s, std::uint64_t& out) {
    if (s.empty() || s.size() > 19) return false;
    std::uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<std::uint64_t>(c - '0');
    }
    out = v;
    return true;
}

}  // namespace

// ---------------------------------------------------------------- SHA-256
void Sha256::reset() {
    // FIPS 180-4 initial hash values (square roots of first 8 primes).
    state_ = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
              0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    bufferLen_ = 0;
    totalLen_ = 0;
}

void Sha256::compress(const std::uint8_t* block) {
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = (std::uint32_t(block[i * 4]) << 24) |
               (std::uint32_t(block[i * 4 + 1]) << 16) |
               (std::uint32_t(block[i * 4 + 2]) << 8) |
               std::uint32_t(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^
                                 (w[i - 15] >> 3);
        const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^
                                 (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
    std::uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const std::uint32_t ch = (e & f) ^ (~e & g);
        const std::uint32_t t1 = h + s1 + ch + kK[i] + w[i];
        const std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t t2 = s0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
    state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
}

void Sha256::update(std::span<const std::uint8_t> data) {
    totalLen_ += data.size();
    while (!data.empty()) {
        const std::size_t take =
            std::min(data.size(), buffer_.size() - bufferLen_);
        std::memcpy(buffer_.data() + bufferLen_, data.data(), take);
        bufferLen_ += take;
        data = data.subspan(take);
        if (bufferLen_ == buffer_.size()) {
            compress(buffer_.data());
            bufferLen_ = 0;
        }
    }
}

void Sha256::update(std::string_view text) {
    update(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

Sha256::Digest Sha256::final() {
    const std::uint64_t bitLen = totalLen_ * 8;
    const std::uint8_t padStart = 0x80;
    // Feed padding through update() but keep totalLen_ for the length field:
    // save/restore around it since update() counts bytes.
    const std::uint64_t saved = totalLen_;
    update(std::span<const std::uint8_t>(&padStart, 1));
    const std::uint8_t zero = 0;
    while (bufferLen_ != 56) update(std::span<const std::uint8_t>(&zero, 1));
    std::uint8_t lenBlock[8];
    for (int i = 0; i < 8; ++i)
        lenBlock[i] = static_cast<std::uint8_t>(bitLen >> (56 - 8 * i));
    update(std::span<const std::uint8_t>(lenBlock, 8));
    totalLen_ = saved;
    Digest out{};
    for (int i = 0; i < 8; ++i) {
        out[i * 4] = static_cast<std::uint8_t>(state_[i] >> 24);
        out[i * 4 + 1] = static_cast<std::uint8_t>(state_[i] >> 16);
        out[i * 4 + 2] = static_cast<std::uint8_t>(state_[i] >> 8);
        out[i * 4 + 3] = static_cast<std::uint8_t>(state_[i]);
    }
    reset();
    return out;
}

Sha256::Digest Sha256::hash(std::span<const std::uint8_t> data) {
    Sha256 h;
    h.update(data);
    return h.final();
}
Sha256::Digest Sha256::hash(std::string_view text) {
    Sha256 h;
    h.update(text);
    return h.final();
}
std::string Sha256::toHex(const Digest& d) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (std::uint8_t b : d) {
        out += kHex[b >> 4];
        out += kHex[b & 0xF];
    }
    return out;
}
std::string Sha256::hashHex(std::span<const std::uint8_t> data) {
    return toHex(hash(data));
}
std::string Sha256::hashHex(std::string_view text) {
    return toHex(hash(text));
}
bool Sha256::isHexDigest(std::string_view hex) {
    if (hex.size() != 64) return false;
    for (char c : hex)
        if (!std::isxdigit((unsigned char)c)) return false;
    return true;
}
std::optional<Sha256::Digest> Sha256::fromHex(std::string_view hex) {
    if (!isHexDigest(hex)) return std::nullopt;
    auto nib = [](char c) -> std::uint8_t {
        if (c >= '0' && c <= '9') return static_cast<std::uint8_t>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<std::uint8_t>(c - 'a' + 10);
        return static_cast<std::uint8_t>(c - 'A' + 10);
    };
    Digest d{};
    for (std::size_t i = 0; i < d.size(); ++i)
        d[i] = static_cast<std::uint8_t>((nib(hex[i * 2]) << 4) |
                                         nib(hex[i * 2 + 1]));
    return d;
}

// ------------------------------------------------------------------- types
const char* kindName(AssetKind k) {
    switch (k) {
        case AssetKind::Fixture: return "fixture";
        case AssetKind::Media: return "media";
        case AssetKind::Model: return "model";
        case AssetKind::Gobo: return "gobo";
        case AssetKind::Audio: return "audio";
        case AssetKind::Other: return "other";
    }
    return "other";
}
std::optional<AssetKind> parseKind(std::string_view name) {
    const std::string n = lower(name);
    if (n == "fixture") return AssetKind::Fixture;
    if (n == "media") return AssetKind::Media;
    if (n == "model") return AssetKind::Model;
    if (n == "gobo") return AssetKind::Gobo;
    if (n == "audio") return AssetKind::Audio;
    if (n == "other") return AssetKind::Other;
    return std::nullopt;
}
const char* integrityName(Integrity s) {
    switch (s) {
        case Integrity::Unknown: return "unknown";
        case Integrity::Ok: return "ok";
        case Integrity::Missing: return "missing";
        case Integrity::Corrupt: return "corrupt";
    }
    return "unknown";
}

// ---------------------------------------------------------------- registry
bool AssetRegistry::isSafeRelativePath(std::string_view path) {
    if (path.empty() || path.front() == '/' || path.back() == '/')
        return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t slash = path.find('/', start);
        const std::string_view comp =
            path.substr(start, slash == std::string_view::npos
                                   ? std::string_view::npos
                                   : slash - start);
        if (comp.empty() || comp == "." || comp == "..") return false;
        for (char c : comp)
            if (c == '\\' || (unsigned char)c < 0x20) return false;
        if (slash == std::string_view::npos) break;
        start = slash + 1;
    }
    return true;
}

AssetRegistry::Blob* AssetRegistry::blobFor(const std::string& hashHex) {
    for (auto& [h, b] : blobs_)
        if (h == hashHex) return &b;
    return nullptr;
}
const AssetRegistry::Blob* AssetRegistry::blobFor(
    const std::string& hashHex) const {
    for (const auto& [h, b] : blobs_)
        if (h == hashHex) return &b;
    return nullptr;
}
AssetEntry* AssetRegistry::entryFor(const std::string& id) {
    for (auto& e : entries_)
        if (e.id == id) return &e;
    return nullptr;
}
const AssetEntry* AssetRegistry::find(const std::string& id) const {
    for (const auto& e : entries_)
        if (e.id == id) return &e;
    return nullptr;
}

std::string AssetRegistry::addEntry(std::string name, AssetKind kind,
                                    std::string path, std::string hashHex,
                                    std::uint64_t size,
                                    const std::uint8_t* data, bool hasData) {
    if (name.empty() || !isSafeRelativePath(path) ||
        !Sha256::isHexDigest(hashHex))
        return "";
    hashHex = lower(hashHex);
    for (const auto& e : entries_)
        if (e.logicalName == name && e.path == path && e.sha256 == hashHex)
            return e.id;  // idempotent re-registration
    Blob* blob = blobFor(hashHex);
    if (blob != nullptr) {
        if (blob->sizeBytes != size) return "";  // hash/size contradiction
        ++dedupHits_;
        if (hasData && !blob->hasData) {  // external blob gains its bytes
            blob->data.assign(data, data + size);
            blob->hasData = true;
        }
    } else {
        Blob b;
        b.sizeBytes = size;
        b.hasData = hasData;
        if (hasData) b.data.assign(data, data + size);
        blobs_.emplace_back(hashHex, std::move(b));
        blob = &blobs_.back().second;
    }
    ++blob->entryRefs;
    char idBuf[24];
    std::snprintf(idBuf, sizeof idBuf, "ast-%04d", nextId_++);
    AssetEntry e;
    e.id = idBuf;
    e.logicalName = std::move(name);
    e.kind = kind;
    e.path = std::move(path);
    e.sha256 = hashHex;
    e.sizeBytes = size;
    e.inMemory = blob->hasData;
    entries_.push_back(std::move(e));
    return entries_.back().id;
}

std::string AssetRegistry::registerBytes(std::string logicalName,
                                         AssetKind kind, std::string path,
                                         std::span<const std::uint8_t> data) {
    return addEntry(std::move(logicalName), kind, std::move(path),
                    Sha256::hashHex(data), data.size(), data.data(), true);
}
std::string AssetRegistry::registerText(std::string logicalName,
                                        AssetKind kind, std::string path,
                                        std::string_view text) {
    return registerBytes(
        std::move(logicalName), kind, std::move(path),
        std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}
std::string AssetRegistry::registerExternal(std::string logicalName,
                                            AssetKind kind, std::string path,
                                            std::string sha256Hex,
                                            std::uint64_t sizeBytes) {
    return addEntry(std::move(logicalName), kind, std::move(path),
                    std::move(sha256Hex), sizeBytes, nullptr, false);
}

bool AssetRegistry::acquire(const std::string& id) {
    AssetEntry* e = entryFor(id);
    if (e == nullptr) return false;
    ++e->pins;
    return true;
}
bool AssetRegistry::release(const std::string& id) {
    AssetEntry* e = entryFor(id);
    if (e == nullptr || e->pins <= 0) return false;
    --e->pins;
    return true;
}
void AssetRegistry::dropBlobRef(const std::string& hashHex) {
    for (auto it = blobs_.begin(); it != blobs_.end(); ++it) {
        if (it->first != hashHex) continue;
        if (--it->second.entryRefs <= 0) blobs_.erase(it);
        return;
    }
}
bool AssetRegistry::remove(const std::string& id) {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->id != id) continue;
        if (it->pins > 0) return false;  // still referenced by the show
        const std::string hash = it->sha256;
        entries_.erase(it);
        dropBlobRef(hash);
        return true;
    }
    return false;
}
int AssetRegistry::blobRefCount(const std::string& sha256Hex) const {
    const std::string h = lower(sha256Hex);
    const Blob* b = blobFor(h);
    if (b == nullptr) return -1;
    int pins = 0;
    for (const auto& e : entries_)
        if (e.sha256 == h) pins += e.pins;
    return b->entryRefs + pins;
}
std::size_t AssetRegistry::pruneMissing() {
    std::vector<std::string> doomed;
    for (const auto& e : entries_)
        if (e.status == Integrity::Missing && e.pins == 0)
            doomed.push_back(e.id);
    std::size_t n = 0;
    for (const std::string& id : doomed)
        if (remove(id)) ++n;
    return n;
}

Integrity AssetRegistry::verifyBytes(const std::string& id,
                                     std::span<const std::uint8_t> data) {
    AssetEntry* e = entryFor(id);
    if (e == nullptr) return Integrity::Unknown;
    e->status = (data.size() == e->sizeBytes &&
                 Sha256::hashHex(data) == e->sha256)
                    ? Integrity::Ok
                    : Integrity::Corrupt;
    return e->status;
}

Integrity AssetRegistry::verifyEntry(const std::string& id,
                                     const std::string& rootDir) {
    AssetEntry* e = entryFor(id);
    if (e == nullptr) return Integrity::Unknown;
    const Blob* blob = blobFor(e->sha256);
    if (blob != nullptr && blob->hasData) {
        e->inMemory = true;
        e->status = (blob->data.size() == e->sizeBytes &&
                     Sha256::hashHex(std::span<const std::uint8_t>(
                         blob->data.data(), blob->data.size())) == e->sha256)
                        ? Integrity::Ok
                        : Integrity::Corrupt;
        return e->status;
    }
    e->inMemory = false;
    std::string full = rootDir;
    if (!full.empty() && full.back() != '/') full += '/';
    full += e->path;
    std::ifstream in(full, std::ios::binary);
    if (!in) {
        e->status = Integrity::Missing;
        return e->status;
    }
    Sha256 h;
    std::uint64_t total = 0;
    std::array<char, 8192> chunk{};
    while (in) {
        in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const std::streamsize got = in.gcount();
        if (got <= 0) break;
        total += static_cast<std::uint64_t>(got);
        h.update(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(chunk.data()),
            static_cast<std::size_t>(got)));
    }
    e->status = (total == e->sizeBytes &&
                 Sha256::toHex(h.final()) == e->sha256)
                    ? Integrity::Ok
                    : Integrity::Corrupt;
    return e->status;
}

RegistryStats AssetRegistry::verifyAll(const std::string& rootDir) {
    std::vector<std::string> ids;
    for (const auto& e : entries_) ids.push_back(e.id);
    for (const std::string& id : ids) verifyEntry(id, rootDir);
    return stats();
}

std::vector<AssetEntry> AssetRegistry::entries() const { return entries_; }
std::vector<AssetEntry> AssetRegistry::byKind(AssetKind kind) const {
    std::vector<AssetEntry> out;
    for (const auto& e : entries_)
        if (e.kind == kind) out.push_back(e);
    return out;
}
std::vector<AssetEntry> AssetRegistry::byStatus(Integrity status) const {
    std::vector<AssetEntry> out;
    for (const auto& e : entries_)
        if (e.status == status) out.push_back(e);
    return out;
}
std::vector<AssetEntry> AssetRegistry::findByHash(
    const std::string& sha256Hex) const {
    const std::string h = lower(sha256Hex);
    std::vector<AssetEntry> out;
    for (const auto& e : entries_)
        if (e.sha256 == h) out.push_back(e);
    return out;
}
std::vector<AssetEntry> AssetRegistry::search(std::string_view needle) const {
    const std::string n = lower(needle);
    std::vector<AssetEntry> out;
    for (const auto& e : entries_)
        if (lower(e.logicalName).find(n) != std::string::npos ||
            lower(e.path).find(n) != std::string::npos)
            out.push_back(e);
    return out;
}
std::vector<std::string> AssetRegistry::duplicateHashes() const {
    std::vector<std::string> out;
    for (const auto& [h, b] : blobs_)
        if (b.entryRefs > 1) out.push_back(h);
    std::sort(out.begin(), out.end());
    return out;
}
RegistryStats AssetRegistry::stats() const {
    RegistryStats s;
    s.entries = entries_.size();
    s.blobs = blobs_.size();
    s.dedupHits = dedupHits_;
    for (const auto& e : entries_) {
        s.logicalBytes += e.sizeBytes;
        switch (e.status) {
            case Integrity::Ok: ++s.ok; break;
            case Integrity::Missing: ++s.missing; break;
            case Integrity::Corrupt: ++s.corrupt; break;
            case Integrity::Unknown: ++s.unknown; break;
        }
        if (e.pins > 0) ++s.pinnedEntries;
        s.totalPins += e.pins;
    }
    for (const auto& [h, b] : blobs_) s.storedBytes += b.sizeBytes;
    s.savedBytes = s.logicalBytes > s.storedBytes
                       ? s.logicalBytes - s.storedBytes
                       : 0;
    return s;
}

std::string AssetRegistry::exportManifest() const {
    std::string out = "LUMEN-ASSETS-MANIFEST\t1\n";
    for (const auto& e : entries_) {
        out += escapeField(e.id);
        out += '\t';
        out += kindName(e.kind);
        out += '\t';
        out += escapeField(e.logicalName);
        out += '\t';
        out += escapeField(e.path);
        out += '\t';
        out += std::to_string(e.sizeBytes);
        out += '\t';
        out += e.sha256;
        out += '\n';
    }
    return out;
}

ImportResult AssetRegistry::importManifest(std::string_view manifest) {
    ImportResult r;
    AssetRegistry fresh;
    std::size_t lineNo = 0;
    std::size_t start = 0;
    bool headerSeen = false;
    while (start <= manifest.size()) {
        const std::size_t nl = manifest.find('\n', start);
        std::string_view line =
            manifest.substr(start, nl == std::string_view::npos
                                       ? std::string_view::npos
                                       : nl - start);
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) {
            if (!headerSeen) {
                if (line != "LUMEN-ASSETS-MANIFEST\t1") {
                    r.error = "line " + std::to_string(lineNo) +
                              ": bad manifest header";
                    return r;
                }
                headerSeen = true;
            } else {
                const auto parts = splitTabs(line);
                std::string id, name, path;
                std::uint64_t size = 0;
                const auto kind =
                    parts.size() == 6 ? parseKind(parts[1]) : std::nullopt;
                if (parts.size() != 6 || !unescapeField(parts[0], id) ||
                    !kind.has_value() || !unescapeField(parts[2], name) ||
                    !unescapeField(parts[3], path) ||
                    !parseU64(parts[4], size) ||
                    !Sha256::isHexDigest(parts[5]) ||
                    !isSafeRelativePath(path) || name.empty()) {
                    r.error = "line " + std::to_string(lineNo) +
                              ": malformed asset row";
                    return r;
                }
                if (fresh.registerExternal(name, *kind, path,
                                           std::string(parts[5]), size)
                        .empty()) {
                    r.error = "line " + std::to_string(lineNo) +
                              ": rejected asset row";
                    return r;
                }
                ++r.imported;
            }
        }
        if (nl == std::string_view::npos) break;
        start = nl + 1;
    }
    if (!headerSeen) {
        r.error = "line 1: bad manifest header";
        return r;
    }
    *this = std::move(fresh);  // atomic swap only after full validation
    r.ok = true;
    return r;
}

std::string AssetRegistry::summary() const {
    const RegistryStats s = stats();
    std::string out = "assets entries=" + std::to_string(s.entries) +
                      " blobs=" + std::to_string(s.blobs) +
                      " dedupHits=" + std::to_string(s.dedupHits) +
                      " ok=" + std::to_string(s.ok) +
                      " missing=" + std::to_string(s.missing) +
                      " corrupt=" + std::to_string(s.corrupt) +
                      " unknown=" + std::to_string(s.unknown) +
                      " pins=" + std::to_string(s.totalPins) +
                      " logical=" + std::to_string(s.logicalBytes) + "B" +
                      " stored=" + std::to_string(s.storedBytes) + "B" +
                      " saved=" + std::to_string(s.savedBytes) + "B\n";
    for (const auto& e : entries_) {
        out += e.id + " " + kindName(e.kind) + " " + e.logicalName + " " +
               e.path + " " + std::to_string(e.sizeBytes) + "B sha256=" +
               e.sha256.substr(0, 12) + "... " + integrityName(e.status) +
               " pins=" + std::to_string(e.pins) + "\n";
    }
    return out;
}

void AssetRegistry::clear() {
    entries_.clear();
    blobs_.clear();
    dedupHits_ = 0;
    nextId_ = 1;
}

AssetRegistry makeDemoRegistry() {
    AssetRegistry reg;
    const std::string media = "LUMEN-SIM-MEDIA-LOOP-FRAMES-0123456789";
    const std::string fixtureId = reg.registerText(
        "wash-profile", AssetKind::Fixture, "fixtures/wash-profile.json",
        "{\"fixture\":\"wash\",\"channels\":16}");
    reg.registerText("loop-intro", AssetKind::Media, "media/loop-intro.mp4",
                     media);
    reg.registerText("loop-intro-copy", AssetKind::Media,
                     "media/backup/loop-intro.mp4", media);  // dedup hit
    reg.registerText("truss-3m", AssetKind::Model, "models/truss-3m.glb",
                     "glTF-SIM-truss-geometry");
    reg.registerExternal("star-gobo", AssetKind::Gobo, "gobos/star.png",
                         Sha256::hashHex(std::string_view("star")), 4);
    const std::string audioId = reg.registerExternal(
        "sting", AssetKind::Audio, "audio/sting.wav",
        Sha256::hashHex(std::string_view("expected-sting-bytes")), 20);
    reg.acquire(fixtureId);
    reg.verifyAll("/nonexistent-lumen-show-folder");  // gobo -> missing
    const std::string wrong = "tampered-sting-bytes";  // same length, bad hash
    reg.verifyBytes(audioId,
                    std::span<const std::uint8_t>(
                        reinterpret_cast<const std::uint8_t*>(wrong.data()),
                        wrong.size()));
    return reg;
}

}  // namespace lumen::assets
