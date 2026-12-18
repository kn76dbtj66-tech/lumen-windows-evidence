#include "lumen/reliability/common.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace lumen::reliability {
namespace fs = std::filesystem;

std::uint32_t crc32(const std::string& data) {
    static std::uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    std::uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char b : data) crc = table[(crc ^ b) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

std::uint64_t fnv1a64(const std::string& data) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char b : data) { h ^= b; h *= 1099511628211ull; }
    return h;
}

std::string hex64(std::uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx",
                  static_cast<unsigned long long>(v));
    return buf;
}
std::string hex32(std::uint32_t v) {
    char buf[9];
    std::snprintf(buf, sizeof buf, "%08x", v);
    return buf;
}

std::string base64Encode(const std::string& data) {
    static const char* kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        const std::size_t rem = data.size() - i;
        std::uint32_t n = static_cast<unsigned char>(data[i]) << 16;
        if (rem > 1) n |= static_cast<unsigned char>(data[i + 1]) << 8;
        if (rem > 2) n |= static_cast<unsigned char>(data[i + 2]);
        out.push_back(kAlphabet[(n >> 18) & 63]);
        out.push_back(kAlphabet[(n >> 12) & 63]);
        out.push_back(rem > 1 ? kAlphabet[(n >> 6) & 63] : '=');
        out.push_back(rem > 2 ? kAlphabet[n & 63] : '=');
    }
    return out;
}

bool base64Decode(const std::string& text, std::string& out) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.clear();
    if (text.empty()) return true;
    if (text.size() % 4 != 0) return false;
    for (std::size_t i = 0; i < text.size(); i += 4) {
        const bool last = i + 4 == text.size();
        int pad = 0;
        if (text[i + 3] == '=') ++pad;
        if (text[i + 2] == '=') ++pad;
        if (pad && !last) return false;
        std::uint32_t n = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = text[i + k];
            if (c == '=') { n <<= 6; continue; }
            const int v = val(c);
            if (v < 0) return false;
            n = (n << 6) | static_cast<std::uint32_t>(v);
        }
        out.push_back(static_cast<char>((n >> 16) & 0xFF));
        if (pad < 2) out.push_back(static_cast<char>((n >> 8) & 0xFF));
        if (pad < 1) out.push_back(static_cast<char>(n & 0xFF));
    }
    return true;
}

Result ensureParentDir(const std::string& path) {
    const fs::path parent = fs::path(path).parent_path();
    if (parent.empty()) return Result::success();
    std::error_code ec;
    fs::create_directories(parent, ec);
    if (ec) return Result::fail("cannot create directory " + parent.string() +
                                ": " + ec.message());
    return Result::success();
}

Result atomicWriteFile(const std::string& path, const std::string& content) {
    if (auto r = ensureParentDir(path); !r) return r;
#if defined(_WIN32)
    const long pid = static_cast<long>(_getpid());
#else
    const long pid = static_cast<long>(::getpid());
#endif
    const std::string tmp = path + ".tmp." + std::to_string(pid);
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        if (!o) return Result::fail("cannot open temp file " + tmp);
        o.write(content.data(), static_cast<std::streamsize>(content.size()));
        o.flush();
        if (!o) {
            std::error_code ec; fs::remove(tmp, ec);
            return Result::fail("write failed for " + tmp);
        }
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) { // some filesystems refuse rename-over: remove then rename
        std::error_code ec2;
        fs::remove(path, ec2);
        fs::rename(tmp, path, ec);
        if (ec) return Result::fail("rename to " + path + " failed: " + ec.message());
    }
    return Result::success();
}

Result appendFile(const std::string& path, const std::string& content) {
    if (auto r = ensureParentDir(path); !r) return r;
    std::ofstream o(path, std::ios::binary | std::ios::app);
    if (!o) return Result::fail("cannot open for append: " + path);
    o.write(content.data(), static_cast<std::streamsize>(content.size()));
    o.flush();
    if (!o) return Result::fail("append failed: " + path);
    return Result::success();
}

Result readFile(const std::string& path, std::string& out) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec); // stat BEFORE reading (F1)
    if (ec) return Result::fail("cannot open: " + path);
    if (size > kMaxFileBytes)
        return Result::fail("file too large: " + path + " is " +
                            std::to_string(size) + " bytes, cap is " +
                            std::to_string(kMaxFileBytes) +
                            " bytes (kMaxFileBytes)");
    std::ifstream in(path, std::ios::binary);
    if (!in) return Result::fail("cannot open: " + path);
    std::string text(static_cast<std::size_t>(size), '\0');
    if (size > 0) in.read(text.data(), static_cast<std::streamsize>(size));
    if (static_cast<std::uintmax_t>(in.gcount()) != size ||
        in.peek() != EOF)
        return Result::fail("read failed: " + path); // truncated/grew
    out = std::move(text);
    return Result::success();
}

bool fileExists(const std::string& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}
std::int64_t fileSize(const std::string& path) {
    std::error_code ec;
    const auto n = fs::file_size(path, ec);
    return ec ? -1 : static_cast<std::int64_t>(n);
}
std::int64_t fileModifiedMs(const std::string& path) {
    std::error_code ec;
    const auto t = fs::last_write_time(path, ec);
    if (ec) return 0;
    const auto sys = std::chrono::time_point_cast<std::chrono::milliseconds>(
        t - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return sys.time_since_epoch().count();
}
std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string jsonEscape(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else out.push_back(static_cast<char>(c));
        }
    }
    return out + "\"";
}

bool isSecretKey(const std::string& key) {
    std::string k;
    for (char c : key) k.push_back(static_cast<char>(std::tolower((unsigned char)c)));
    for (const char* needle : {"password", "passwd", "secret", "token",
                               "api_key", "apikey", "credential", "private",
                               "auth", "session", "cookie"})
        if (k.find(needle) != std::string::npos) return true;
    return false;
}

std::map<std::string, std::string> redactConfig(
    const std::map<std::string, std::string>& config) {
    auto out = config;
    for (auto& [k, v] : out)
        if (isSecretKey(k) && !v.empty()) v = "<redacted>";
    return out;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t nl = text.find('\n', start);
        if (nl == std::string::npos) { lines.push_back(text.substr(start)); break; }
        std::string line = text.substr(start, nl - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
        start = nl + 1;
    }
    return lines;
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

} // namespace lumen::reliability
