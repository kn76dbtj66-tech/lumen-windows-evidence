#pragma once
// Minimal ZIP container reader (GDTF/MVR are ZIP files). Own implementation:
// central-directory parsing, stored (0) and deflate (8) entries with an own
// inflate (RFC 1951: stored/fixed/dynamic Huffman blocks), CRC-32 verified.
// Extraction is to memory only; entry names are never written to disk here.
// Limits guard against zip bombs. ZIP64 and encryption are rejected.
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::persist::zip {

inline constexpr std::size_t kMaxEntryBytes = 64u * 1024 * 1024;
inline constexpr std::size_t kMaxEntries = 4096;

struct Entry {
    std::string name;
    std::uint16_t method = 0; // 0 stored, 8 deflate
    std::uint32_t crc = 0;
    std::uint64_t compressedSize = 0;
    std::uint64_t uncompressedSize = 0;
    std::uint64_t localOffset = 0;
};

struct Archive {
    bool ok = false;
    std::string error;
    std::vector<std::uint8_t> bytes; // whole container, kept for extraction
    std::vector<Entry> entries;

    [[nodiscard]] const Entry* find(const std::string& name) const; // exact, then basename
    // Extract + CRC-verify one entry. ok=false with error on any mismatch.
    bool extract(const Entry& entry, std::vector<std::uint8_t>& out,
                 std::string& error) const;
    bool extractText(const std::string& name, std::string& out,
                     std::string& error) const;
};

Archive openBytes(std::vector<std::uint8_t> bytes);
Archive openFile(const std::string& path);
bool looksLikeZip(const std::vector<std::uint8_t>& bytes);

// Raw inflate (RFC 1951). Exposed for tests.
bool inflate(const std::uint8_t* data, std::size_t size, std::size_t expectedSize,
             std::vector<std::uint8_t>& out, std::string& error);

} // namespace lumen::persist::zip
