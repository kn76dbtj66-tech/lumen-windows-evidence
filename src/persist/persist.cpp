#include "lumen/persist/persist.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX  // keep windows.h min/max macros out of std::min/std::max
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>  // getpid (unique compaction tmp name)
#endif

namespace lumen::persist {
namespace fs = std::filesystem;
namespace {

// API paths are UTF-8; fs::path(std::string) would decode
// them with the ANSI code page on Windows and mangle non-ASCII names.
fs::path utf8Path(const std::string& s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}
std::string pathUtf8(const fs::path& p) {
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}
unsigned long long processId() {
#if defined(_WIN32)
    return static_cast<unsigned long long>(GetCurrentProcessId());
#else
    return static_cast<unsigned long long>(getpid());
#endif
}

// --- SHA-256 (FIPS 180-4) ---------------------------------------------------
struct Sha256 {
    std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                           0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::uint64_t len = 0;
    std::uint8_t buf[64]{};
    std::size_t buflen = 0;
    static std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const std::uint8_t* p) {
        static constexpr std::uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
            0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
            0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
            0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
            0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
            0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
            0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
            0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
            0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(p[i * 4]) << 24) | (std::uint32_t(p[i * 4 + 1]) << 16) |
                   (std::uint32_t(p[i * 4 + 2]) << 8) | std::uint32_t(p[i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5],
                      g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ (~e & g);
            const std::uint32_t t1 = hh + s1 + ch + k[i] + w[i];
            const std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t t2 = s0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    void update(const std::uint8_t* data, std::size_t size) {
        len += size;
        while (size > 0) {
            const std::size_t take = std::min(size, 64 - buflen);
            std::memcpy(buf + buflen, data, take);
            buflen += take; data += take; size -= take;
            if (buflen == 64) { block(buf); buflen = 0; }
        }
    }
    std::array<std::uint8_t, 32> finish() {
        const std::uint64_t bits = len * 8;
        const std::uint8_t pad = 0x80;
        update(&pad, 1);
        const std::uint8_t zero = 0;
        while (buflen != 56) update(&zero, 1);
        std::uint8_t lenbuf[8];
        for (int i = 0; i < 8; ++i) lenbuf[i] = std::uint8_t(bits >> (56 - 8 * i));
        // Feed length without touching `len` accounting again.
        for (std::uint8_t byte : lenbuf) {
            buf[buflen++] = byte;
            if (buflen == 64) { block(buf); buflen = 0; }
        }
        std::array<std::uint8_t, 32> out{};
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 4; ++j)
                out[static_cast<std::size_t>(i * 4 + j)] =
                    std::uint8_t(h[i] >> (24 - 8 * j));
        return out;
    }
};

std::int64_t nowOrSystem(std::int64_t now) {
    if (now != 0) return now;
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}
std::string b64encode(const std::string& in) {
    if (in.empty()) return "-";
    static constexpr char kTable[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < in.size(); i += 3) {
        const std::size_t rem = in.size() - i;
        std::uint32_t v = std::uint32_t(static_cast<unsigned char>(in[i])) << 16;
        if (rem > 1) v |= std::uint32_t(static_cast<unsigned char>(in[i + 1])) << 8;
        if (rem > 2) v |= static_cast<unsigned char>(in[i + 2]);
        out += kTable[(v >> 18) & 63];
        out += kTable[(v >> 12) & 63];
        out += rem > 1 ? kTable[(v >> 6) & 63] : '=';
        out += rem > 2 ? kTable[v & 63] : '=';
    }
    return out;
}
bool b64decode(const std::string& in, std::string& out) {
    out.clear();
    if (in == "-") return true;
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    if (in.size() % 4 != 0) return false;
    for (std::size_t i = 0; i < in.size(); i += 4) {
        int v[4], pad = 0;
        for (int j = 0; j < 4; ++j) {
            if (in[i + static_cast<std::size_t>(j)] == '=') { v[j] = 0; ++pad; }
            else {
                v[j] = val(in[i + static_cast<std::size_t>(j)]);
                if (v[j] < 0) return false;
            }
        }
        const std::uint32_t n =
            (std::uint32_t(v[0]) << 18) | (std::uint32_t(v[1]) << 12) |
            (std::uint32_t(v[2]) << 6) | std::uint32_t(v[3]);
        out += static_cast<char>((n >> 16) & 0xFF);
        if (pad < 2) out += static_cast<char>((n >> 8) & 0xFF);
        if (pad < 1) out += static_cast<char>(n & 0xFF);
    }
    return true;
}

// --- Store interface ---------------------------------------------------------
struct Store {
    virtual ~Store() = default;
    virtual std::string name() const = 0;
    virtual Result setMeta(const std::string& k, const std::string& v) = 0;
    virtual std::optional<std::string> meta(const std::string& k) = 0;
    virtual Result putProject(ProjectRecord& rec) = 0;
    virtual std::optional<ProjectRecord> projectById(std::int64_t id) = 0;
    virtual std::optional<ProjectRecord> projectByPath(const std::string& path) = 0;
    virtual std::vector<ProjectRecord> listProjects() = 0;
    virtual Result deleteProject(std::int64_t id) = 0;
    virtual Result putAsset(AssetRecord& rec) = 0;
    virtual std::vector<AssetRecord> listAssets(std::int64_t projectId) = 0;
    virtual Result deleteAsset(std::int64_t id) = 0;
    virtual Result putRecent(const RecentEntry& e) = 0;
    virtual std::optional<RecentEntry> recentByPath(const std::string& path) = 0;
    virtual std::vector<RecentEntry> listRecent() = 0; // newest first
    virtual Result deleteRecent(const std::string& path) = 0;
    virtual Result clearRecent() = 0;
    virtual Result putBackup(BackupRecord& rec) = 0;
    virtual std::vector<BackupRecord> listBackups(std::int64_t projectId) = 0;
    virtual Result deleteBackup(std::int64_t id) = 0;
    virtual Result compact() = 0;
    virtual std::string journalMode() const { return name(); }
    virtual Result integrityCheck() { return Result::success(); }
    virtual Result migrate(int /*fromVersion*/) { return Result::success(); }
    virtual bool supportsTransactions() const { return false; }
    virtual Result begin() { return Result::fail(name() + ": no transactions"); }
    virtual Result commit() { return Result::fail(name() + ": no transactions"); }
    virtual Result rollback() { return Result::success(); }
};

bool byModifiedDesc(const ProjectRecord& a, const ProjectRecord& b) {
    return a.modifiedAt != b.modifiedAt ? a.modifiedAt > b.modifiedAt : a.id > b.id;
}
bool byRecentDesc(const RecentEntry& a, const RecentEntry& b) {
    return a.lastOpenedAt != b.lastOpenedAt ? a.lastOpenedAt > b.lastOpenedAt
                                            : a.path < b.path;
}
bool byCreatedDesc(const BackupRecord& a, const BackupRecord& b) {
    return a.createdAt != b.createdAt ? a.createdAt > b.createdAt : a.id > b.id;
}

// --- Append-log store --------------------------------------------------------
class LogStore final : public Store {
public:
    std::string path;
    std::map<std::string, std::string> meta_;
    std::map<std::int64_t, ProjectRecord> projects_;
    std::map<std::int64_t, AssetRecord> assets_;
    std::map<std::string, RecentEntry> recent_;
    std::map<std::int64_t, BackupRecord> backups_;
    std::int64_t nextProject = 1, nextAsset = 1, nextBackup = 1;

    std::string name() const override { return "append-log"; }

    static std::string line(const std::string& tag,
                            const std::vector<std::string>& fields) {
        std::string out = tag;
        for (const auto& f : fields) { out += '\t'; out += b64encode(f); }
        out += '\n';
        return out;
    }
    static std::string num(std::int64_t v) { return std::to_string(v); }
    Result append(const std::string& text) {
        std::ofstream out(utf8Path(path), std::ios::app | std::ios::binary);
        if (!out) return Result::fail("append-log: cannot open " + path);
        out << text;
        out.flush();
        return out ? Result::success() : Result::fail("append-log: write failed");
    }
    Result open() {
        std::ifstream in(utf8Path(path), std::ios::binary);
        if (!in) return append(""); // create empty log
        std::string l;
        while (std::getline(in, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (!l.empty()) apply(l); // malformed/torn lines are skipped
        }
        return Result::success();
    }
    void apply(const std::string& l) {
        std::vector<std::string> parts;
        std::size_t pos = 0;
        for (;;) {
            const auto tab = l.find('\t', pos);
            parts.push_back(l.substr(pos, tab == std::string::npos
                                              ? std::string::npos
                                              : tab - pos));
            if (tab == std::string::npos) break;
            pos = tab + 1;
        }
        std::vector<std::string> f;
        for (std::size_t i = 1; i < parts.size(); ++i) {
            std::string decoded;
            if (!b64decode(parts[i], decoded)) return;
            f.push_back(std::move(decoded));
        }
        auto get = [&](std::size_t i) { return i < f.size() ? f[i] : std::string{}; };
        auto geti = [&](std::size_t i) {
            return static_cast<std::int64_t>(std::atoll(get(i).c_str()));
        };
        const std::string& tag = parts[0];
        if (tag == "M" && f.size() == 2) meta_[f[0]] = f[1];
        else if (tag == "P" && f.size() == 7) {
            ProjectRecord r;
            r.id = geti(0); r.name = get(1); r.path = get(2); r.payload = get(3);
            r.checksum = get(4); r.createdAt = geti(5); r.modifiedAt = geti(6);
            projects_[r.id] = r;
            nextProject = std::max(nextProject, r.id + 1);
        } else if (tag == "DP" && f.size() == 1) {
            const auto id = geti(0);
            projects_.erase(id);
            for (auto it = assets_.begin(); it != assets_.end();)
                it = it->second.projectId == id ? assets_.erase(it) : std::next(it);
            for (auto it = backups_.begin(); it != backups_.end();)
                it = it->second.projectId == id ? backups_.erase(it) : std::next(it);
        } else if (tag == "A" && f.size() == 8) {
            AssetRecord r;
            r.id = geti(0); r.projectId = geti(1); r.kind = get(2); r.name = get(3);
            r.path = get(4); r.checksum = get(5); r.size = geti(6);
            r.registeredAt = geti(7);
            assets_[r.id] = r;
            nextAsset = std::max(nextAsset, r.id + 1);
        } else if (tag == "DA" && f.size() == 1) assets_.erase(geti(0));
        else if (tag == "R" && f.size() == 4) {
            RecentEntry e{get(0), get(1), geti(2), geti(3)};
            recent_[e.path] = e;
        } else if (tag == "DR" && f.size() == 1) recent_.erase(get(0));
        else if (tag == "CR") recent_.clear();
        else if (tag == "B" && f.size() == 6) {
            BackupRecord r;
            r.id = geti(0); r.projectId = geti(1); r.path = get(2);
            r.checksum = get(3); r.size = geti(4); r.createdAt = geti(5);
            backups_[r.id] = r;
            nextBackup = std::max(nextBackup, r.id + 1);
        } else if (tag == "DB" && f.size() == 1) backups_.erase(geti(0));
    }

    Result setMeta(const std::string& k, const std::string& v) override {
        auto r = append(line("M", {k, v}));
        if (r) meta_[k] = v;
        return r;
    }
    std::optional<std::string> meta(const std::string& k) override {
        const auto it = meta_.find(k);
        return it == meta_.end() ? std::nullopt : std::optional(it->second);
    }
    Result putProject(ProjectRecord& rec) override {
        if (rec.id == 0) rec.id = nextProject;
        auto r = append(line("P", {num(rec.id), rec.name, rec.path, rec.payload,
                                   rec.checksum, num(rec.createdAt),
                                   num(rec.modifiedAt)}));
        if (r) {
            projects_[rec.id] = rec;
            nextProject = std::max(nextProject, rec.id + 1);
        }
        return r;
    }
    std::optional<ProjectRecord> projectById(std::int64_t id) override {
        const auto it = projects_.find(id);
        return it == projects_.end() ? std::nullopt : std::optional(it->second);
    }
    std::optional<ProjectRecord> projectByPath(const std::string& p) override {
        for (const auto& [id, rec] : projects_)
            if (rec.path == p) return rec;
        return std::nullopt;
    }
    std::vector<ProjectRecord> listProjects() override {
        std::vector<ProjectRecord> out;
        for (const auto& [id, rec] : projects_) {
            ProjectRecord copy = rec;
            copy.payload.clear();
            out.push_back(std::move(copy));
        }
        std::sort(out.begin(), out.end(), byModifiedDesc);
        return out;
    }
    Result deleteProject(std::int64_t id) override {
        auto r = append(line("DP", {num(id)}));
        if (r) {
            std::string record = line("DP", {num(id)});
            record.pop_back(); // trailing newline
            apply(record);
        }
        return r;
    }
    Result putAsset(AssetRecord& rec) override {
        for (const auto& [id, a] : assets_)
            if (a.projectId == rec.projectId && a.path == rec.path) rec.id = id;
        if (rec.id == 0) rec.id = nextAsset;
        auto r = append(line("A", {num(rec.id), num(rec.projectId), rec.kind,
                                   rec.name, rec.path, rec.checksum, num(rec.size),
                                   num(rec.registeredAt)}));
        if (r) {
            assets_[rec.id] = rec;
            nextAsset = std::max(nextAsset, rec.id + 1);
        }
        return r;
    }
    std::vector<AssetRecord> listAssets(std::int64_t projectId) override {
        std::vector<AssetRecord> out;
        for (const auto& [id, a] : assets_)
            if (a.projectId == projectId) out.push_back(a);
        return out;
    }
    Result deleteAsset(std::int64_t id) override {
        auto r = append(line("DA", {num(id)}));
        if (r) assets_.erase(id);
        return r;
    }
    Result putRecent(const RecentEntry& e) override {
        auto r = append(line("R", {e.path, e.name, num(e.lastOpenedAt),
                                   num(e.openCount)}));
        if (r) recent_[e.path] = e;
        return r;
    }
    std::optional<RecentEntry> recentByPath(const std::string& p) override {
        const auto it = recent_.find(p);
        return it == recent_.end() ? std::nullopt : std::optional(it->second);
    }
    std::vector<RecentEntry> listRecent() override {
        std::vector<RecentEntry> out;
        for (const auto& [p, e] : recent_) out.push_back(e);
        std::sort(out.begin(), out.end(), byRecentDesc);
        return out;
    }
    Result deleteRecent(const std::string& p) override {
        auto r = append(line("DR", {p}));
        if (r) recent_.erase(p);
        return r;
    }
    Result clearRecent() override {
        auto r = append(line("CR", {}));
        if (r) recent_.clear();
        return r;
    }
    Result putBackup(BackupRecord& rec) override {
        if (rec.id == 0) rec.id = nextBackup;
        auto r = append(line("B", {num(rec.id), num(rec.projectId), rec.path,
                                   rec.checksum, num(rec.size),
                                   num(rec.createdAt)}));
        if (r) {
            backups_[rec.id] = rec;
            nextBackup = std::max(nextBackup, rec.id + 1);
        }
        return r;
    }
    std::vector<BackupRecord> listBackups(std::int64_t projectId) override {
        std::vector<BackupRecord> out;
        for (const auto& [id, b] : backups_)
            if (b.projectId == projectId) out.push_back(b);
        std::sort(out.begin(), out.end(), byCreatedDesc);
        return out;
    }
    Result deleteBackup(std::int64_t id) override {
        auto r = append(line("DB", {num(id)}));
        if (r) backups_.erase(id);
        return r;
    }
    Result integrityCheck() override {
        for (const auto& [id, r] : projects_)
            if (sha256Hex(r.payload) != r.checksum)
                return Result::fail("append-log: payload checksum mismatch, project " +
                                    std::to_string(id));
        return Result::success();
    }
    Result compact() override {
        static std::atomic<unsigned long long> seq{0};
        const std::string tmp = path + ".compact." +
                                std::to_string(processId()) + "." +
                                std::to_string(seq.fetch_add(1)) + ".tmp";
        {
            std::ofstream out(utf8Path(tmp), std::ios::binary | std::ios::trunc);
            if (!out) return Result::fail("append-log: cannot write " + tmp);
            for (const auto& [k, v] : meta_) out << line("M", {k, v});
            for (const auto& [id, r] : projects_)
                out << line("P", {num(r.id), r.name, r.path, r.payload, r.checksum,
                                  num(r.createdAt), num(r.modifiedAt)});
            for (const auto& [id, a] : assets_)
                out << line("A", {num(a.id), num(a.projectId), a.kind, a.name,
                                  a.path, a.checksum, num(a.size),
                                  num(a.registeredAt)});
            for (const auto& [p, e] : recent_)
                out << line("R", {e.path, e.name, num(e.lastOpenedAt),
                                  num(e.openCount)});
            for (const auto& [id, b] : backups_)
                out << line("B", {num(b.id), num(b.projectId), b.path, b.checksum,
                                  num(b.size), num(b.createdAt)});
            out.flush();
            if (!out) {
                std::error_code ec;
                fs::remove(utf8Path(tmp), ec);
                return Result::fail("append-log: compaction write failed");
            }
        }
        // Replace atomically: fs::rename cannot overwrite on Windows, and
        // remove-then-rename would lose the log if the rename then failed.
        std::error_code ec;
#if defined(_WIN32)
        if (!MoveFileExW(utf8Path(tmp).c_str(), utf8Path(path).c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            ec = std::error_code(static_cast<int>(GetLastError()),
                                 std::system_category());
#else
        fs::rename(utf8Path(tmp), utf8Path(path), ec);
#endif
        if (ec) {
            std::error_code ignored;
            fs::remove(utf8Path(tmp), ignored);
            return Result::fail("append-log: compaction rename failed");
        }
        return Result::success();
    }
};

// --- SQLite store (C API loaded dynamically) ----------------------------------
struct SqliteApi {
    void* lib = nullptr;
    bool loaded = false;
    std::string loadedName; // library that loaded, or the one requested
    using Db = struct sqlite3;
    using Stmt = struct sqlite3_stmt;
    int (*open)(const char*, Db**) = nullptr;
    int (*close)(Db*) = nullptr;
    int (*exec)(Db*, const char*, int (*)(void*, int, char**, char**), void*,
                char**) = nullptr;
    int (*prepare)(Db*, const char*, int, Stmt**, const char**) = nullptr;
    int (*bindText)(Stmt*, int, const char*, int, void (*)(void*)) = nullptr;
    int (*bindInt64)(Stmt*, int, std::int64_t) = nullptr;
    int (*step)(Stmt*) = nullptr;
    const unsigned char* (*columnText)(Stmt*, int) = nullptr;
    std::int64_t (*columnInt64)(Stmt*, int) = nullptr;
    int (*finalize)(Stmt*) = nullptr;
    const char* (*errmsg)(Db*) = nullptr;
    std::int64_t (*lastRowId)(Db*) = nullptr;
    const char* (*libversion)() = nullptr;
    void (*freeMem)(void*) = nullptr;

    bool load() {
        if (loaded) return true;
        // Explicit library (bundled DLL / absent-library test): only it.
        const char* env = std::getenv("LUMEN_SQLITE_LIBRARY");
        std::vector<std::string> candidates;
        if (env && *env) candidates.emplace_back(env);
#if defined(_WIN32)
        else candidates = {"sqlite3.dll", "winsqlite3.dll"};
        for (const auto& n : candidates) {
            lib = LoadLibraryA(n.c_str());
            if (lib) { loadedName = n; break; }
        }
        if (!lib) { loadedName = candidates.front(); return false; }
        auto sym = [&](const char* n) {
            return reinterpret_cast<void*>(
                GetProcAddress(static_cast<HMODULE>(lib), n));
        };
#else
        if (candidates.empty())
#if defined(__APPLE__)
            candidates = {"libsqlite3.dylib", "/usr/lib/libsqlite3.dylib"};
#else
            candidates = {"libsqlite3.so.0", "libsqlite3.so"};
#endif
        for (const auto& n : candidates) {
            lib = dlopen(n.c_str(), RTLD_NOW | RTLD_LOCAL);
            if (lib) { loadedName = n; break; }
        }
        if (!lib) { loadedName = candidates.front(); return false; }
        auto sym = [&](const char* n) { return dlsym(lib, n); };
#endif
        open = reinterpret_cast<decltype(open)>(sym("sqlite3_open"));
        close = reinterpret_cast<decltype(close)>(sym("sqlite3_close"));
        exec = reinterpret_cast<decltype(exec)>(sym("sqlite3_exec"));
        prepare = reinterpret_cast<decltype(prepare)>(sym("sqlite3_prepare_v2"));
        bindText = reinterpret_cast<decltype(bindText)>(sym("sqlite3_bind_text"));
        bindInt64 = reinterpret_cast<decltype(bindInt64)>(sym("sqlite3_bind_int64"));
        step = reinterpret_cast<decltype(step)>(sym("sqlite3_step"));
        columnText = reinterpret_cast<decltype(columnText)>(sym("sqlite3_column_text"));
        columnInt64 =
            reinterpret_cast<decltype(columnInt64)>(sym("sqlite3_column_int64"));
        finalize = reinterpret_cast<decltype(finalize)>(sym("sqlite3_finalize"));
        errmsg = reinterpret_cast<decltype(errmsg)>(sym("sqlite3_errmsg"));
        lastRowId = reinterpret_cast<decltype(lastRowId)>(sym("sqlite3_last_insert_rowid"));
        libversion = reinterpret_cast<decltype(libversion)>(sym("sqlite3_libversion"));
        freeMem = reinterpret_cast<decltype(freeMem)>(sym("sqlite3_free"));
        loaded = open && close && exec && prepare && bindText && bindInt64 && step &&
                 columnText && columnInt64 && finalize && errmsg && lastRowId;
        if (!loaded) { // wrong/partial library: do not cache as available
#if defined(_WIN32)
            FreeLibrary(static_cast<HMODULE>(lib));
#else
            dlclose(lib);
#endif
            lib = nullptr;
        }
        return loaded;
    }
};
SqliteApi& sqliteApi() {
    static SqliteApi api;
    return api;
}
constexpr int kSqliteOk = 0, kSqliteRow = 100, kSqliteDone = 101;

class SqliteStore final : public Store {
public:
    SqliteApi& api = sqliteApi();
    SqliteApi::Db* db = nullptr;
    ~SqliteStore() override {
        if (db) api.close(db);
    }
    std::string name() const override { return "sqlite"; }
    std::string lastError() const {
        return db && api.errmsg ? api.errmsg(db) : "sqlite error";
    }
    Result execSql(const char* sql) {
        char* msg = nullptr;
        if (api.exec(db, sql, nullptr, nullptr, &msg) != kSqliteOk) {
            const std::string e = msg ? msg : lastError();
            if (msg && api.freeMem) api.freeMem(msg);
            return Result::fail("sqlite: " + e);
        }
        return Result::success();
    }
    // First column of first row as text (PRAGMA results); "" on error.
    std::string scalarText(const char* sql) {
        SqliteApi::Stmt* stmt = nullptr;
        std::string out;
        if (api.prepare(db, sql, -1, &stmt, nullptr) == kSqliteOk &&
            api.step(stmt) == kSqliteRow) {
            const unsigned char* t = api.columnText(stmt, 0);
            if (t) out = reinterpret_cast<const char*>(t);
        }
        if (stmt) api.finalize(stmt);
        return out;
    }
    Result open(const std::string& path) {
        if (api.open(path.c_str(), &db) != kSqliteOk) {
            const std::string e = lastError();
            if (db) { api.close(db); db = nullptr; }
            return Result::fail("sqlite: cannot open " + path + ": " + e);
        }
        auto fail = [&](const std::string& e) {
            api.close(db); db = nullptr;
            return Result::fail(e);
        };
        // WAL is a requirement, not a hope: verify the mode actually took
        // (it silently stays "delete" on some filesystems / corrupt files).
        const std::string mode = scalarText("PRAGMA journal_mode=WAL");
        if (mode != "wal")
            return fail("sqlite: WAL unavailable for " + path + " (journal_mode=" +
                        (mode.empty() ? lastError() : mode) + ")");
        auto r = execSql("PRAGMA synchronous=FULL; PRAGMA foreign_keys=ON;"
                         "PRAGMA busy_timeout=5000;"
                         "PRAGMA wal_autocheckpoint=1000;");
        if (!r) return fail(r.error);
        // Corruption gate: a garbage/truncated file must fail here, labelled,
        // never be served or silently replaced by the fallback backend.
        const std::string quick = scalarText("PRAGMA quick_check");
        if (quick != "ok")
            return fail("sqlite: integrity quick_check failed for " + path +
                        ": " + (quick.empty() ? lastError() : quick));
        r = execSql(
            "CREATE TABLE IF NOT EXISTS meta(k TEXT PRIMARY KEY, v TEXT);"
            "CREATE TABLE IF NOT EXISTS projects(id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " name TEXT NOT NULL, path TEXT, payload TEXT, checksum TEXT,"
            " created_at INTEGER, modified_at INTEGER);"
            "CREATE INDEX IF NOT EXISTS idx_projects_path ON projects(path);"
            "CREATE TABLE IF NOT EXISTS assets(id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " project_id INTEGER, kind TEXT, name TEXT, path TEXT, checksum TEXT,"
            " size INTEGER, registered_at INTEGER, UNIQUE(project_id, path));"
            "CREATE TABLE IF NOT EXISTS recent(path TEXT PRIMARY KEY, name TEXT,"
            " last_opened_at INTEGER, open_count INTEGER);"
            "CREATE TABLE IF NOT EXISTS backups(id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " project_id INTEGER, path TEXT, checksum TEXT, size INTEGER,"
            " created_at INTEGER);");
        if (!r) return fail(r.error);
        return Result::success();
    }
    std::string journalMode() const override { return "wal"; }
    Result integrityCheck() override {
        const std::string full = scalarText("PRAGMA integrity_check");
        if (full != "ok")
            return Result::fail("sqlite: integrity_check: " +
                                (full.empty() ? lastError() : full));
        Query q(*this, "PRAGMA foreign_key_check");
        if (q.row()) return Result::fail("sqlite: foreign_key_check violation");
        // Payload checksums: catches tampering quick_check cannot see.
        Query p(*this, "SELECT id,payload,checksum FROM projects");
        while (p.row())
            if (sha256Hex(p.colText(1)) != p.colText(2))
                return Result::fail("sqlite: payload checksum mismatch, project " +
                                    std::to_string(p.colNum(0)));
        return Result::success();
    }
    Result migrate(int /*fromVersion*/) override {
        // v1 -> v2 (and fresh v0): lookup indexes + user_version mirror.
        // Idempotent; run inside the caller's open() before serving.
        auto r = execSql(
            "BEGIN IMMEDIATE;"
            "CREATE INDEX IF NOT EXISTS idx_projects_modified"
            " ON projects(modified_at DESC, id DESC);"
            "CREATE INDEX IF NOT EXISTS idx_assets_project ON assets(project_id);"
            "CREATE INDEX IF NOT EXISTS idx_backups_project"
            " ON backups(project_id, created_at DESC);");
        if (!r) { execSql("ROLLBACK"); return r; }
        r = execSql(("PRAGMA user_version=" + std::to_string(kSchemaVersion)).c_str());
        if (r) r = execSql("COMMIT");
        if (!r) execSql("ROLLBACK");
        return r;
    }
    bool supportsTransactions() const override { return true; }
    Result begin() override { return execSql("BEGIN IMMEDIATE"); }
    Result commit() override { return execSql("COMMIT"); }
    Result rollback() override { return execSql("ROLLBACK"); }
    struct Query {
        SqliteStore& s;
        SqliteApi::Stmt* stmt = nullptr;
        bool ok = false;
        Query(SqliteStore& store, const char* sql) : s(store) {
            ok = s.api.prepare(s.db, sql, -1, &stmt, nullptr) == kSqliteOk;
        }
        ~Query() { if (stmt) s.api.finalize(stmt); }
        Query& text(int i, const std::string& v) {
            s.api.bindText(stmt, i, v.c_str(), static_cast<int>(v.size()),
                           reinterpret_cast<void (*)(void*)>(-1)); // SQLITE_TRANSIENT
            return *this;
        }
        Query& num(int i, std::int64_t v) {
            s.api.bindInt64(stmt, i, v);
            return *this;
        }
        bool row() { return ok && s.api.step(stmt) == kSqliteRow; }
        Result done() {
            if (!ok) return Result::fail("sqlite: " + s.lastError());
            const int rc = s.api.step(stmt);
            return (rc == kSqliteDone || rc == kSqliteRow)
                       ? Result::success()
                       : Result::fail("sqlite: " + s.lastError());
        }
        std::string colText(int i) {
            const unsigned char* t = s.api.columnText(stmt, i);
            return t ? reinterpret_cast<const char*>(t) : std::string{};
        }
        std::int64_t colNum(int i) { return s.api.columnInt64(stmt, i); }
    };
    static ProjectRecord readProject(Query& q, bool withPayload) {
        ProjectRecord r;
        r.id = q.colNum(0); r.name = q.colText(1); r.path = q.colText(2);
        if (withPayload) r.payload = q.colText(3);
        r.checksum = q.colText(4); r.createdAt = q.colNum(5);
        r.modifiedAt = q.colNum(6);
        return r;
    }
    Result setMeta(const std::string& k, const std::string& v) override {
        return Query(*this, "INSERT INTO meta(k,v) VALUES(?1,?2)"
                            " ON CONFLICT(k) DO UPDATE SET v=excluded.v")
            .text(1, k).text(2, v).done();
    }
    std::optional<std::string> meta(const std::string& k) override {
        Query q(*this, "SELECT v FROM meta WHERE k=?1");
        q.text(1, k);
        if (q.row()) return q.colText(0);
        return std::nullopt;
    }
    Result putProject(ProjectRecord& rec) override {
        Result r;
        if (rec.id == 0) {
            r = Query(*this, "INSERT INTO projects(name,path,payload,checksum,"
                             "created_at,modified_at) VALUES(?1,?2,?3,?4,?5,?6)")
                    .text(1, rec.name).text(2, rec.path).text(3, rec.payload)
                    .text(4, rec.checksum).num(5, rec.createdAt)
                    .num(6, rec.modifiedAt).done();
            if (r) rec.id = api.lastRowId(db);
        } else {
            r = Query(*this, "INSERT INTO projects(id,name,path,payload,checksum,"
                             "created_at,modified_at) VALUES(?1,?2,?3,?4,?5,?6,?7)"
                             " ON CONFLICT(id) DO UPDATE SET name=excluded.name,"
                             " path=excluded.path, payload=excluded.payload,"
                             " checksum=excluded.checksum,"
                             " modified_at=excluded.modified_at")
                    .num(1, rec.id).text(2, rec.name).text(3, rec.path)
                    .text(4, rec.payload).text(5, rec.checksum)
                    .num(6, rec.createdAt).num(7, rec.modifiedAt).done();
        }
        return r;
    }
    std::optional<ProjectRecord> projectById(std::int64_t id) override {
        Query q(*this, "SELECT id,name,path,payload,checksum,created_at,modified_at"
                       " FROM projects WHERE id=?1");
        q.num(1, id);
        if (q.row()) return readProject(q, true);
        return std::nullopt;
    }
    std::optional<ProjectRecord> projectByPath(const std::string& p) override {
        Query q(*this, "SELECT id,name,path,payload,checksum,created_at,modified_at"
                       " FROM projects WHERE path=?1 ORDER BY modified_at DESC LIMIT 1");
        q.text(1, p);
        if (q.row()) return readProject(q, true);
        return std::nullopt;
    }
    std::vector<ProjectRecord> listProjects() override {
        std::vector<ProjectRecord> out;
        Query q(*this, "SELECT id,name,path,'',checksum,created_at,modified_at"
                       " FROM projects ORDER BY modified_at DESC, id DESC");
        while (q.row()) out.push_back(readProject(q, false));
        return out;
    }
    Result deleteProject(std::int64_t id) override {
        auto r = execSql("SAVEPOINT lumen_delete_project");
        if (!r) return r;
        r = Query(*this, "DELETE FROM assets WHERE project_id=?1").num(1, id).done();
        if (r) r = Query(*this, "DELETE FROM backups WHERE project_id=?1")
                       .num(1, id).done();
        if (r) r = Query(*this, "DELETE FROM projects WHERE id=?1").num(1, id).done();
        execSql(r ? "RELEASE lumen_delete_project"
                  : "ROLLBACK TO lumen_delete_project");
        return r;
    }
    Result putAsset(AssetRecord& rec) override {
        auto r = Query(*this, "INSERT INTO assets(project_id,kind,name,path,checksum,"
                              "size,registered_at) VALUES(?1,?2,?3,?4,?5,?6,?7)"
                              " ON CONFLICT(project_id,path) DO UPDATE SET"
                              " kind=excluded.kind, name=excluded.name,"
                              " checksum=excluded.checksum, size=excluded.size,"
                              " registered_at=excluded.registered_at")
                     .num(1, rec.projectId).text(2, rec.kind).text(3, rec.name)
                     .text(4, rec.path).text(5, rec.checksum).num(6, rec.size)
                     .num(7, rec.registeredAt).done();
        if (r) {
            Query q(*this, "SELECT id FROM assets WHERE project_id=?1 AND path=?2");
            q.num(1, rec.projectId).text(2, rec.path);
            if (q.row()) rec.id = q.colNum(0);
        }
        return r;
    }
    std::vector<AssetRecord> listAssets(std::int64_t projectId) override {
        std::vector<AssetRecord> out;
        Query q(*this, "SELECT id,project_id,kind,name,path,checksum,size,"
                       "registered_at FROM assets WHERE project_id=?1 ORDER BY id");
        q.num(1, projectId);
        while (q.row()) {
            AssetRecord a;
            a.id = q.colNum(0); a.projectId = q.colNum(1); a.kind = q.colText(2);
            a.name = q.colText(3); a.path = q.colText(4); a.checksum = q.colText(5);
            a.size = q.colNum(6); a.registeredAt = q.colNum(7);
            out.push_back(std::move(a));
        }
        return out;
    }
    Result deleteAsset(std::int64_t id) override {
        return Query(*this, "DELETE FROM assets WHERE id=?1").num(1, id).done();
    }
    Result putRecent(const RecentEntry& e) override {
        return Query(*this, "INSERT INTO recent(path,name,last_opened_at,open_count)"
                            " VALUES(?1,?2,?3,?4) ON CONFLICT(path) DO UPDATE SET"
                            " name=excluded.name,"
                            " last_opened_at=excluded.last_opened_at,"
                            " open_count=excluded.open_count")
            .text(1, e.path).text(2, e.name).num(3, e.lastOpenedAt)
            .num(4, e.openCount).done();
    }
    std::optional<RecentEntry> recentByPath(const std::string& p) override {
        Query q(*this, "SELECT path,name,last_opened_at,open_count FROM recent"
                       " WHERE path=?1");
        q.text(1, p);
        if (q.row())
            return RecentEntry{q.colText(0), q.colText(1), q.colNum(2), q.colNum(3)};
        return std::nullopt;
    }
    std::vector<RecentEntry> listRecent() override {
        std::vector<RecentEntry> out;
        Query q(*this, "SELECT path,name,last_opened_at,open_count FROM recent"
                       " ORDER BY last_opened_at DESC, path ASC");
        while (q.row())
            out.push_back({q.colText(0), q.colText(1), q.colNum(2), q.colNum(3)});
        return out;
    }
    Result deleteRecent(const std::string& p) override {
        return Query(*this, "DELETE FROM recent WHERE path=?1").text(1, p).done();
    }
    Result clearRecent() override { return execSql("DELETE FROM recent"); }
    Result putBackup(BackupRecord& rec) override {
        auto r = Query(*this, "INSERT INTO backups(project_id,path,checksum,size,"
                              "created_at) VALUES(?1,?2,?3,?4,?5)")
                     .num(1, rec.projectId).text(2, rec.path).text(3, rec.checksum)
                     .num(4, rec.size).num(5, rec.createdAt).done();
        if (r) rec.id = api.lastRowId(db);
        return r;
    }
    std::vector<BackupRecord> listBackups(std::int64_t projectId) override {
        std::vector<BackupRecord> out;
        Query q(*this, "SELECT id,project_id,path,checksum,size,created_at"
                       " FROM backups WHERE project_id=?1"
                       " ORDER BY created_at DESC, id DESC");
        q.num(1, projectId);
        while (q.row()) {
            BackupRecord b;
            b.id = q.colNum(0); b.projectId = q.colNum(1); b.path = q.colText(2);
            b.checksum = q.colText(3); b.size = q.colNum(4);
            b.createdAt = q.colNum(5);
            out.push_back(std::move(b));
        }
        return out;
    }
    Result deleteBackup(std::int64_t id) override {
        return Query(*this, "DELETE FROM backups WHERE id=?1").num(1, id).done();
    }
    Result compact() override { return execSql("VACUUM"); }
};

} // namespace

// --- Public helpers ----------------------------------------------------------
std::string sha256Hex(const std::uint8_t* data, std::size_t size) {
    Sha256 ctx;
    ctx.update(data, size);
    const auto digest = ctx.finish();
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    for (std::uint8_t byte : digest) {
        out += kHex[byte >> 4];
        out += kHex[byte & 0xF];
    }
    return out;
}
std::uint32_t crc32(const std::uint8_t* data, std::size_t size) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i)
        crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}
Result sha256File(const std::string& path, std::string& hexOut,
                  std::int64_t& sizeOut) {
    std::ifstream in(utf8Path(path), std::ios::binary);
    if (!in) return Result::fail("cannot open file: " + path);
    Sha256 ctx;
    sizeOut = 0;
    std::array<char, 65536> buf;
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const auto n = static_cast<std::size_t>(in.gcount());
        ctx.update(reinterpret_cast<const std::uint8_t*>(buf.data()), n);
        sizeOut += static_cast<std::int64_t>(n);
    }
    const auto digest = ctx.finish();
    static constexpr char kHex[] = "0123456789abcdef";
    hexOut.clear();
    for (std::uint8_t byte : digest) {
        hexOut += kHex[byte >> 4];
        hexOut += kHex[byte & 0xF];
    }
    return Result::success();
}
bool sqliteAvailable() { return sqliteApi().load(); }
std::string sqliteLibraryVersion() {
    auto& api = sqliteApi();
    return api.load() && api.libversion ? api.libversion() : std::string{};
}
std::string sqliteLibraryName() {
    auto& api = sqliteApi();
    api.load();
    return api.loadedName;
}

// --- ProjectDb facade --------------------------------------------------------
struct ProjectDb::Impl {
    std::unique_ptr<Store> store;
};
ProjectDb::ProjectDb() : impl_(std::make_unique<Impl>()) {}
ProjectDb::~ProjectDb() = default;

Result ProjectDb::open(const std::string& path, Backend backend) {
    close();
    std::error_code ec;
    const fs::path parent = utf8Path(path).parent_path();
    if (!parent.empty()) fs::create_directories(parent, ec);

    if (backend != Backend::AppendLog) {
        if (!sqliteApi().load()) {
            // Graceful absence, labelled: explicit Sqlite fails, Auto falls
            // back to the append-log (its own .log suffix, never the DB path).
            if (backend == Backend::Sqlite)
                return Result::fail("sqlite: shared library not found (" +
                                    sqliteApi().loadedName +
                                    "); backend unavailable");
        } else {
            auto store = std::make_unique<SqliteStore>();
            auto r = store->open(path);
            if (!r) return r; // corrupt/unopenable: never mask with fallback
            impl_->store = std::move(store);
        }
    }
    if (!impl_->store) {
        auto store = std::make_unique<LogStore>();
        store->path = backend == Backend::Auto ? path + ".log" : path;
        auto r = store->open();
        if (!r) return r;
        impl_->store = std::move(store);
    }
    // Schema versioning + migration.
    const auto version = impl_->store->meta("schema_version");
    const int from = version ? std::atoi(version->c_str()) : 0;
    if (version && (from <= 0 || std::to_string(from) != *version)) {
        const std::string v = *version;
        close();
        return Result::fail("database schema_version is corrupt: '" + v + "'");
    }
    if (from > kSchemaVersion) {
        close();
        return Result::fail("database schema v" + std::to_string(from) +
                            " is newer than supported v" +
                            std::to_string(kSchemaVersion));
    }
    if (from < kSchemaVersion) {
        auto r = impl_->store->migrate(from);
        if (r) r = impl_->store->setMeta("schema_version",
                                         std::to_string(kSchemaVersion));
        if (!r) { close(); return r; }
    }
    return Result::success();
}
void ProjectDb::close() { impl_->store.reset(); }
bool ProjectDb::isOpen() const { return impl_->store != nullptr; }
std::string ProjectDb::backendName() const {
    return impl_->store ? impl_->store->name() : std::string{};
}
int ProjectDb::schemaVersion() const {
    if (!impl_->store) return 0;
    const auto v = impl_->store->meta("schema_version");
    return v ? std::atoi(v->c_str()) : 0;
}

std::string ProjectDb::journalMode() const {
    return impl_->store ? impl_->store->journalMode() : std::string{};
}
Result ProjectDb::integrityCheck() {
    if (!impl_->store) return Result::fail("database not open");
    return impl_->store->integrityCheck();
}
Result ProjectDb::runInTransaction(const std::function<Result()>& body) {
    if (!impl_->store) return Result::fail("database not open");
    if (!impl_->store->supportsTransactions())
        return Result::fail(impl_->store->name() +
                            ": transactions/atomic save unavailable "
                            "(SQLite library absent?)");
    auto r = impl_->store->begin();
    if (!r) return r;
    try {
        r = body();
    } catch (const std::exception& e) {
        impl_->store->rollback();
        return Result::fail(std::string("transaction rolled back: ") + e.what());
    } catch (...) {
        impl_->store->rollback();
        return Result::fail("transaction rolled back: unknown exception");
    }
    if (!r) {
        impl_->store->rollback();
        return r;
    }
    return impl_->store->commit();
}
Result ProjectDb::upsertProject(ProjectRecord& rec, std::int64_t now) {
    if (!impl_->store) return Result::fail("database not open");
    const std::int64_t ts = nowOrSystem(now);
    if (rec.id != 0) {
        if (const auto existing = impl_->store->projectById(rec.id))
            rec.createdAt = existing->createdAt;
    }
    if (rec.createdAt == 0) rec.createdAt = ts;
    rec.modifiedAt = ts;
    rec.checksum = sha256Hex(rec.payload);
    return impl_->store->putProject(rec);
}
static bool payloadIntact(const ProjectRecord& r) {
    return sha256Hex(r.payload) == r.checksum;
}
std::optional<ProjectRecord> ProjectDb::projectById(std::int64_t id) {
    if (!impl_->store) return std::nullopt;
    auto r = impl_->store->projectById(id);
    if (r && !payloadIntact(*r)) return std::nullopt; // corrupt: never serve
    return r;
}
Result ProjectDb::loadProject(std::int64_t id, ProjectRecord& out) {
    if (!impl_->store) return Result::fail("database not open");
    auto r = impl_->store->projectById(id);
    if (!r) return Result::fail("project not found: " + std::to_string(id));
    if (!payloadIntact(*r))
        return Result::fail("payload checksum mismatch (corrupt/tampered), "
                            "project " + std::to_string(id));
    out = *r;
    return Result::success();
}
std::optional<ProjectRecord> ProjectDb::projectByPath(const std::string& path) {
    if (!impl_->store) return std::nullopt;
    auto r = impl_->store->projectByPath(path);
    if (r && !payloadIntact(*r)) return std::nullopt;
    return r;
}
std::vector<ProjectRecord> ProjectDb::listProjects() {
    return impl_->store ? impl_->store->listProjects()
                        : std::vector<ProjectRecord>{};
}
Result ProjectDb::deleteProject(std::int64_t id) {
    if (!impl_->store) return Result::fail("database not open");
    return impl_->store->deleteProject(id);
}
Result ProjectDb::registerAsset(AssetRecord& rec, std::int64_t now) {
    if (!impl_->store) return Result::fail("database not open");
    auto r = sha256File(rec.path, rec.checksum, rec.size);
    if (!r) return r;
    rec.registeredAt = nowOrSystem(now);
    if (rec.name.empty()) rec.name = pathUtf8(utf8Path(rec.path).filename());
    return impl_->store->putAsset(rec);
}
std::vector<AssetRecord> ProjectDb::listAssets(std::int64_t projectId) {
    return impl_->store ? impl_->store->listAssets(projectId)
                        : std::vector<AssetRecord>{};
}
Result ProjectDb::verifyAsset(const AssetRecord& rec) {
    std::string hex;
    std::int64_t size = 0;
    auto r = sha256File(rec.path, hex, size);
    if (!r) return Result::fail("asset missing/unreadable: " + rec.path);
    if (hex != rec.checksum)
        return Result::fail("asset checksum mismatch (changed on disk): " +
                            rec.path);
    return Result::success();
}
Result ProjectDb::removeAsset(std::int64_t id) {
    if (!impl_->store) return Result::fail("database not open");
    return impl_->store->deleteAsset(id);
}
Result ProjectDb::touchRecent(const std::string& path, const std::string& name,
                              std::int64_t now) {
    if (!impl_->store) return Result::fail("database not open");
    RecentEntry e;
    e.path = path;
    e.name = name.empty() ? pathUtf8(utf8Path(path).stem()) : name;
    e.lastOpenedAt = nowOrSystem(now);
    e.openCount = 1;
    if (const auto existing = impl_->store->recentByPath(path))
        e.openCount = existing->openCount + 1;
    return impl_->store->putRecent(e);
}
std::vector<RecentEntry> ProjectDb::recentProjects(int limit) {
    if (!impl_->store) return {};
    auto all = impl_->store->listRecent();
    if (limit >= 0 && static_cast<int>(all.size()) > limit)
        all.resize(static_cast<std::size_t>(limit));
    return all;
}
Result ProjectDb::pruneRecent(int keep) {
    if (!impl_->store) return Result::fail("database not open");
    const auto all = impl_->store->listRecent();
    for (std::size_t i = static_cast<std::size_t>(std::max(keep, 0));
         i < all.size(); ++i) {
        auto r = impl_->store->deleteRecent(all[i].path);
        if (!r) return r;
    }
    return Result::success();
}
Result ProjectDb::clearRecent() {
    if (!impl_->store) return Result::fail("database not open");
    return impl_->store->clearRecent();
}
Result ProjectDb::createBackup(std::int64_t projectId,
                               const std::string& sourcePath,
                               const std::string& backupDir, int keepN,
                               BackupRecord& out, std::int64_t now) {
    if (!impl_->store) return Result::fail("database not open");
    const std::int64_t ts = nowOrSystem(now);
    std::error_code ec;
    fs::create_directories(utf8Path(backupDir), ec);
    const std::time_t t = static_cast<std::time_t>(ts);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
    const std::string stem = pathUtf8(utf8Path(sourcePath).stem());
    fs::path dest = utf8Path(backupDir) / utf8Path(stem + "." + stamp + ".bak");
    for (int n = 2; fs::exists(dest); ++n)
        dest = utf8Path(backupDir) /
               utf8Path(stem + "." + stamp + "-" + std::to_string(n) + ".bak");
    fs::copy_file(utf8Path(sourcePath), dest, ec);
    if (ec)
        return Result::fail("backup: cannot copy " + sourcePath + " -> " +
                            pathUtf8(dest) + ": " + ec.message());
    out = BackupRecord{};
    out.projectId = projectId;
    out.path = pathUtf8(dest);
    out.createdAt = ts;
    auto r = sha256File(out.path, out.checksum, out.size);
    if (!r) return r;
    r = impl_->store->putBackup(out);
    if (!r) return r;
    if (keepN > 0) { // rotation: newest keepN survive, files included
        const auto all = impl_->store->listBackups(projectId);
        for (std::size_t i = static_cast<std::size_t>(keepN); i < all.size();
             ++i) {
            fs::remove(utf8Path(all[i].path), ec);
            auto dr = impl_->store->deleteBackup(all[i].id);
            if (!dr) return dr;
        }
    }
    return Result::success();
}
std::vector<BackupRecord> ProjectDb::listBackups(std::int64_t projectId) {
    return impl_->store ? impl_->store->listBackups(projectId)
                        : std::vector<BackupRecord>{};
}
Result ProjectDb::compact() {
    if (!impl_->store) return Result::fail("database not open");
    return impl_->store->compact();
}

} // namespace lumen::persist
