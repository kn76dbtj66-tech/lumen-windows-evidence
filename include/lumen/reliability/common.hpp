#pragma once
// LUMEN reliability layer — shared primitives.
// Self-contained (C++20 std only, no Qt, no physical output). All clocks are
// injectable: every API takes an explicit timestamp so behaviour is
// deterministic under test and replayable after a crash.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::reliability {

struct Result {
    bool ok = false;
    std::string error;
    static Result success() { return {true, {}}; }
    static Result fail(std::string e) { return {false, std::move(e)}; }
    explicit operator bool() const { return ok; }
};

// Checksums / hashing (own implementations, no deps).
std::uint32_t crc32(const std::string& data);          // IEEE 802.3
std::uint64_t fnv1a64(const std::string& data);
std::string hex64(std::uint64_t v);
std::string hex32(std::uint32_t v);

// Base64 (standard alphabet, padded). decode returns false on any invalid char.
std::string base64Encode(const std::string& data);
bool base64Decode(const std::string& text, std::string& out);

// File helpers. atomicWriteFile writes "<path>.tmp.<pid>" then renames over
// the target, so a crash mid-write never leaves a torn target file.
Result atomicWriteFile(const std::string& path, const std::string& content);
Result appendFile(const std::string& path, const std::string& content); // creates dirs
// Whole-file read cap, checked via file_size BEFORE reading (finding F1):
// journals, recovered shows and diagnostics zips are the largest inputs
// here, hence 256 MiB; still rejects crafted multi-GB files before OOM.
inline constexpr std::uintmax_t kMaxFileBytes = 256u * 1024 * 1024;
Result readFile(const std::string& path, std::string& out);
bool fileExists(const std::string& path);
std::int64_t fileSize(const std::string& path);        // -1 if missing
std::int64_t fileModifiedMs(const std::string& path);  // 0 if missing
Result ensureParentDir(const std::string& path);
std::int64_t nowMs(); // system clock; tests pass explicit values instead

std::string jsonEscape(const std::string& s); // quoted JSON string literal
// True for config keys that must never leave the machine in a bundle/log.
bool isSecretKey(const std::string& key);
std::map<std::string, std::string> redactConfig(
    const std::map<std::string, std::string>& config);
std::vector<std::string> splitLines(const std::string& text);
std::string trim(const std::string& s);

} // namespace lumen::reliability
