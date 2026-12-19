#include "lumen/persist/zip.hpp"

#include "lumen/persist/persist.hpp" // crc32

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace lumen::persist::zip {
namespace {

// API paths are UTF-8; std::filesystem::path(std::string) would decode
// them with the ANSI code page on Windows and mangle non-ASCII names.
std::filesystem::path utf8Path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

std::uint16_t u16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}
std::uint32_t u32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

// --- Inflate (RFC 1951) -----------------------------------------------------
struct BitReader {
    const std::uint8_t* data;
    std::size_t size;
    std::size_t pos = 0;
    std::uint32_t bitbuf = 0;
    int bitcnt = 0;
    bool ok = true;
    int bits(int need) {
        while (bitcnt < need) {
            if (pos >= size) { ok = false; return 0; }
            bitbuf |= static_cast<std::uint32_t>(data[pos++]) << bitcnt;
            bitcnt += 8;
        }
        const int v = static_cast<int>(bitbuf & ((1u << need) - 1u));
        bitbuf >>= need;
        bitcnt -= need;
        return v;
    }
    void alignByte() {
        const int drop = bitcnt % 8;
        bitbuf >>= drop;
        bitcnt -= drop;
    }
};

struct Huffman {
    std::array<int, 16> counts{};
    std::vector<int> symbols;
    bool build(const std::vector<int>& lengths) {
        counts.fill(0);
        for (int l : lengths) {
            if (l < 0 || l > 15) return false;
            counts[static_cast<std::size_t>(l)]++;
        }
        if (counts[0] == static_cast<int>(lengths.size())) return false; // empty
        int left = 1;
        for (int len = 1; len <= 15; ++len) {
            left <<= 1;
            left -= counts[static_cast<std::size_t>(len)];
            if (left < 0) return false; // over-subscribed
        }
        std::array<int, 16> offs{};
        offs[1] = 0;
        for (int len = 1; len < 15; ++len)
            offs[static_cast<std::size_t>(len) + 1] =
                offs[static_cast<std::size_t>(len)] + counts[static_cast<std::size_t>(len)];
        symbols.assign(lengths.size(), 0);
        for (std::size_t i = 0; i < lengths.size(); ++i)
            if (lengths[i] != 0)
                symbols[static_cast<std::size_t>(
                    offs[static_cast<std::size_t>(lengths[i])]++)] = static_cast<int>(i);
        return true;
    }
    int decode(BitReader& br) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; ++len) {
            code |= br.bits(1);
            if (!br.ok) return -1;
            const int count = counts[static_cast<std::size_t>(len)];
            if (code - first < count)
                return symbols[static_cast<std::size_t>(index + (code - first))];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -1;
    }
};

constexpr std::array<int, 29> kLenBase = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13,
                                           15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                           67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<int, 29> kLenExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                            2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<int, 30> kDistBase = {1,    2,    3,    4,    5,    7,    9,    13,
                                            17,   25,   33,   49,   65,   97,   129,  193,
                                            257,  385,  513,  769,  1025, 1537, 2049, 3073,
                                            4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<int, 30> kDistExtra = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                             6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12,
                                             13, 13};

bool inflateBlock(BitReader& br, const Huffman& lit, const Huffman& dist,
                  std::vector<std::uint8_t>& out, std::size_t cap, std::string& error) {
    for (;;) {
        const int sym = lit.decode(br);
        if (sym < 0) { error = "inflate: bad literal/length code"; return false; }
        if (sym < 256) {
            out.push_back(static_cast<std::uint8_t>(sym));
        } else if (sym == 256) {
            return true;
        } else {
            const int li = sym - 257;
            if (li >= 29) { error = "inflate: bad length symbol"; return false; }
            const int length = kLenBase[static_cast<std::size_t>(li)] +
                               br.bits(kLenExtra[static_cast<std::size_t>(li)]);
            const int dsym = dist.decode(br);
            if (dsym < 0 || dsym >= 30) { error = "inflate: bad distance code"; return false; }
            const int distance = kDistBase[static_cast<std::size_t>(dsym)] +
                                 br.bits(kDistExtra[static_cast<std::size_t>(dsym)]);
            if (!br.ok || distance > static_cast<int>(out.size())) {
                error = "inflate: distance too far back";
                return false;
            }
            const std::size_t from = out.size() - static_cast<std::size_t>(distance);
            for (int i = 0; i < length; ++i)
                out.push_back(out[from + static_cast<std::size_t>(i)]);
        }
        if (!br.ok) { error = "inflate: truncated stream"; return false; }
        if (out.size() > cap) { error = "inflate: output exceeds limit"; return false; }
    }
}

} // namespace

bool inflate(const std::uint8_t* data, std::size_t size, std::size_t expectedSize,
             std::vector<std::uint8_t>& out, std::string& error) {
    out.clear();
    const std::size_t cap = expectedSize > 0 ? expectedSize : kMaxEntryBytes;
    if (cap > kMaxEntryBytes) { error = "inflate: expected size exceeds limit"; return false; }
    out.reserve(cap);
    BitReader br{data, size};
    for (;;) {
        const int bfinal = br.bits(1);
        const int btype = br.bits(2);
        if (!br.ok) { error = "inflate: truncated stream"; return false; }
        if (btype == 0) { // stored
            br.alignByte();
            // Remaining whole bytes are in bitbuf (bitcnt is multiple of 8)
            // followed by data[pos..]; reassemble a byte stream view.
            std::vector<std::uint8_t> pending;
            std::uint32_t bb = br.bitbuf;
            for (int i = 0; i < br.bitcnt / 8; ++i) {
                pending.push_back(static_cast<std::uint8_t>(bb & 0xFF));
                bb >>= 8;
            }
            auto nextByte = [&]() -> int {
                if (!pending.empty()) {
                    const int v = pending.front();
                    pending.erase(pending.begin());
                    return v;
                }
                if (br.pos >= br.size) return -1;
                return br.data[br.pos++];
            };
            const int lo = nextByte(), hi = nextByte();
            const int nlo = nextByte(), nhi = nextByte();
            if (lo < 0 || hi < 0 || nlo < 0 || nhi < 0) {
                error = "inflate: truncated stored block";
                return false;
            }
            const int len = lo | (hi << 8);
            if (len != ((~(nlo | (nhi << 8))) & 0xFFFF)) {
                error = "inflate: stored block LEN/NLEN mismatch";
                return false;
            }
            for (int i = 0; i < len; ++i) {
                const int v = nextByte();
                if (v < 0) { error = "inflate: truncated stored block"; return false; }
                out.push_back(static_cast<std::uint8_t>(v));
                if (out.size() > cap) { error = "inflate: output exceeds limit"; return false; }
            }
            br.bitbuf = 0;
            br.bitcnt = 0;
            // Push back any pending bytes not consumed (only possible if the
            // header straddled; data bytes were consumed in order, so any
            // leftover pending belongs before data[pos..] — rewind pos).
            br.pos -= pending.size();
            // Note: pending bytes came from bitbuf, already past pos; if some
            // remain unconsumed they must be re-read first. They can only
            // remain when len was small; handle by rewinding is wrong in
            // general, so instead fail safe: this path is unreachable because
            // pending holds at most 3 bytes and the 4 header bytes consume
            // them all before payload. Assert by construction.
        } else if (btype == 1 || btype == 2) {
            Huffman lit, dist;
            if (btype == 1) { // fixed
                std::vector<int> ll(288), dl(32);
                for (int i = 0; i < 288; ++i)
                    ll[static_cast<std::size_t>(i)] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                std::fill(dl.begin(), dl.end(), 5);
                if (!lit.build(ll) || !dist.build(dl)) {
                    error = "inflate: bad fixed tables";
                    return false;
                }
            } else { // dynamic
                const int hlit = br.bits(5) + 257;
                const int hdist = br.bits(5) + 1;
                const int hclen = br.bits(4) + 4;
                if (!br.ok || hlit > 288 || hdist > 32) {
                    error = "inflate: bad dynamic header";
                    return false;
                }
                static constexpr std::array<int, 19> kOrder = {
                    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
                std::vector<int> clen(19, 0);
                for (int i = 0; i < hclen; ++i)
                    clen[static_cast<std::size_t>(kOrder[static_cast<std::size_t>(i)])] =
                        br.bits(3);
                Huffman chuff;
                if (!br.ok || !chuff.build(clen)) {
                    error = "inflate: bad code-length table";
                    return false;
                }
                std::vector<int> lengths(static_cast<std::size_t>(hlit + hdist), 0);
                for (std::size_t i = 0; i < lengths.size();) {
                    const int sym = chuff.decode(br);
                    if (sym < 0) { error = "inflate: bad code length symbol"; return false; }
                    if (sym < 16) {
                        lengths[i++] = sym;
                    } else if (sym == 16) {
                        if (i == 0) { error = "inflate: repeat with no previous"; return false; }
                        const int prev = lengths[i - 1];
                        const int rep = 3 + br.bits(2);
                        if (i + static_cast<std::size_t>(rep) > lengths.size()) {
                            error = "inflate: code length overflow";
                            return false;
                        }
                        for (int k = 0; k < rep; ++k) lengths[i++] = prev;
                    } else {
                        const int rep = sym == 17 ? 3 + br.bits(3) : 11 + br.bits(7);
                        if (i + static_cast<std::size_t>(rep) > lengths.size()) {
                            error = "inflate: code length overflow";
                            return false;
                        }
                        i += static_cast<std::size_t>(rep);
                    }
                    if (!br.ok) { error = "inflate: truncated stream"; return false; }
                }
                std::vector<int> ll(lengths.begin(), lengths.begin() + hlit);
                std::vector<int> dl(lengths.begin() + hlit, lengths.end());
                if (ll[256] == 0) { error = "inflate: missing end-of-block code"; return false; }
                // A single distance code of length 1 (rest 0) is legal.
                if (!lit.build(ll) || !dist.build(dl)) {
                    error = "inflate: bad dynamic tables";
                    return false;
                }
            }
            if (!inflateBlock(br, lit, dist, out, cap, error)) return false;
        } else {
            error = "inflate: reserved block type";
            return false;
        }
        if (bfinal) break;
    }
    if (expectedSize > 0 && out.size() != expectedSize) {
        error = "inflate: size mismatch";
        return false;
    }
    return true;
}

// --- ZIP container ----------------------------------------------------------
bool looksLikeZip(const std::vector<std::uint8_t>& b) {
    return b.size() >= 4 && b[0] == 'P' && b[1] == 'K' && b[2] == 3 && b[3] == 4;
}

Archive openBytes(std::vector<std::uint8_t> bytes) {
    Archive a;
    a.bytes = std::move(bytes);
    const auto& b = a.bytes;
    if (b.size() < 22) { a.error = "zip: file too small"; return a; }
    // Find End Of Central Directory (scan last 64KiB + 22).
    std::size_t eocd = SIZE_MAX;
    const std::size_t scan = std::min<std::size_t>(b.size(), 22 + 65536);
    for (std::size_t i = b.size() - 22 + 1; i-- > b.size() - scan;) {
        if (u32(&b[i]) == 0x06054b50u &&
            i + 22 + u16(&b[i + 20]) == b.size()) {
            eocd = i;
            break;
        }
        if (i == 0) break;
    }
    if (eocd == SIZE_MAX) { a.error = "zip: end of central directory not found"; return a; }
    const std::uint16_t count = u16(&b[eocd + 10]);
    const std::uint32_t cdSize = u32(&b[eocd + 12]);
    const std::uint32_t cdOffset = u32(&b[eocd + 16]);
    if (count == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOffset == 0xFFFFFFFFu) {
        a.error = "zip: ZIP64 not supported";
        return a;
    }
    if (count > kMaxEntries) { a.error = "zip: too many entries"; return a; }
    if (static_cast<std::uint64_t>(cdOffset) + cdSize > b.size()) {
        a.error = "zip: central directory out of bounds";
        return a;
    }
    std::size_t pos = cdOffset;
    for (int i = 0; i < count; ++i) {
        if (pos + 46 > b.size() || u32(&b[pos]) != 0x02014b50u) {
            a.error = "zip: bad central directory entry";
            return a;
        }
        Entry e;
        const std::uint16_t flags = u16(&b[pos + 8]);
        e.method = u16(&b[pos + 10]);
        e.crc = u32(&b[pos + 16]);
        e.compressedSize = u32(&b[pos + 20]);
        e.uncompressedSize = u32(&b[pos + 24]);
        const std::uint16_t nameLen = u16(&b[pos + 28]);
        const std::uint16_t extraLen = u16(&b[pos + 30]);
        const std::uint16_t commentLen = u16(&b[pos + 32]);
        e.localOffset = u32(&b[pos + 42]);
        if (pos + 46 + nameLen + extraLen + commentLen > b.size()) {
            a.error = "zip: central directory entry out of bounds";
            return a;
        }
        e.name.assign(reinterpret_cast<const char*>(&b[pos + 46]), nameLen);
        if (flags & 0x1) { a.error = "zip: encrypted entries not supported"; return a; }
        if (e.compressedSize == 0xFFFFFFFFu || e.uncompressedSize == 0xFFFFFFFFu ||
            e.localOffset == 0xFFFFFFFFu) {
            a.error = "zip: ZIP64 not supported";
            return a;
        }
        if (e.uncompressedSize > kMaxEntryBytes) {
            a.error = "zip: entry exceeds size limit: " + e.name;
            return a;
        }
        pos += 46 + nameLen + extraLen + commentLen;
        a.entries.push_back(std::move(e));
    }
    a.ok = true;
    return a;
}

Archive openFile(const std::string& path) {
    std::ifstream in(utf8Path(path), std::ios::binary);
    if (!in) {
        Archive a;
        a.error = "zip: cannot open " + path;
        return a;
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                    std::istreambuf_iterator<char>());
    return openBytes(std::move(bytes));
}

const Entry* Archive::find(const std::string& name) const {
    for (const auto& e : entries)
        if (e.name == name) return &e;
    for (const auto& e : entries) { // basename match (containers nest files)
        const auto slash = e.name.find_last_of('/');
        const std::string base =
            slash == std::string::npos ? e.name : e.name.substr(slash + 1);
        if (base == name) return &e;
    }
    return nullptr;
}

bool Archive::extract(const Entry& e, std::vector<std::uint8_t>& out,
                      std::string& error) const {
    const auto& b = bytes;
    const std::size_t pos = static_cast<std::size_t>(e.localOffset);
    if (pos + 30 > b.size() || u32(&b[pos]) != 0x04034b50u) {
        error = "zip: bad local header for " + e.name;
        return false;
    }
    const std::uint16_t nameLen = u16(&b[pos + 26]);
    const std::uint16_t extraLen = u16(&b[pos + 28]);
    const std::size_t dataPos = pos + 30 + nameLen + extraLen;
    if (dataPos + e.compressedSize > b.size()) {
        error = "zip: entry data out of bounds: " + e.name;
        return false;
    }
    const std::uint8_t* data = &b[dataPos];
    if (e.method == 0) {
        out.assign(data, data + e.compressedSize);
    } else if (e.method == 8) {
        if (!inflate(data, static_cast<std::size_t>(e.compressedSize),
                     static_cast<std::size_t>(e.uncompressedSize), out, error))
            return false;
    } else {
        error = "zip: unsupported compression method " + std::to_string(e.method) +
                " for " + e.name;
        return false;
    }
    if (out.size() != e.uncompressedSize) {
        error = "zip: size mismatch for " + e.name;
        return false;
    }
    if (crc32(out.data(), out.size()) != e.crc) {
        error = "zip: CRC mismatch for " + e.name;
        return false;
    }
    return true;
}

bool Archive::extractText(const std::string& name, std::string& out,
                          std::string& error) const {
    const Entry* e = find(name);
    if (!e) { error = "zip: entry not found: " + name; return false; }
    std::vector<std::uint8_t> raw;
    if (!extract(*e, raw, error)) return false;
    out.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    return true;
}

} // namespace lumen::persist::zip
