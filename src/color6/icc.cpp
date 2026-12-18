// LUMEN color6 — ICC matrix/TRC profile build/parse/convert.
#include "lumen/color6/icc.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace lumen::color6 {
namespace {
using color::clamp01;
using color::clampd;
using Bytes = std::vector<std::uint8_t>;

void putU32(Bytes& b, std::size_t off, std::uint32_t v) {
    b[off] = std::uint8_t(v >> 24); b[off + 1] = std::uint8_t(v >> 16);
    b[off + 2] = std::uint8_t(v >> 8); b[off + 3] = std::uint8_t(v);
}
void putU16(Bytes& b, std::size_t off, std::uint16_t v) {
    b[off] = std::uint8_t(v >> 8); b[off + 1] = std::uint8_t(v);
}
void putSig(Bytes& b, std::size_t off, const char* sig) {
    for (int i = 0; i < 4; ++i) b[off + i] = std::uint8_t(sig[i]);
}
std::uint32_t getU32(const Bytes& b, std::size_t off) {
    return (std::uint32_t(b[off]) << 24) | (std::uint32_t(b[off + 1]) << 16) |
           (std::uint32_t(b[off + 2]) << 8) | std::uint32_t(b[off + 3]);
}
std::uint16_t getU16(const Bytes& b, std::size_t off) {
    return std::uint16_t((std::uint16_t(b[off]) << 8) | b[off + 1]);
}
std::string getSig(const Bytes& b, std::size_t off) {
    return std::string(reinterpret_cast<const char*>(&b[off]), 4);
}
// s15Fixed16
std::int32_t toS15(double v) {
    return static_cast<std::int32_t>(std::lround(clampd(v, -32768, 32767.99998) * 65536.0));
}
double fromS15(std::int32_t v) { return v / 65536.0; }
void appendU32(Bytes& b, std::uint32_t v) {
    b.push_back(std::uint8_t(v >> 24)); b.push_back(std::uint8_t(v >> 16));
    b.push_back(std::uint8_t(v >> 8)); b.push_back(std::uint8_t(v));
}
void appendU16(Bytes& b, std::uint16_t v) {
    b.push_back(std::uint8_t(v >> 8)); b.push_back(std::uint8_t(v));
}
void appendSig(Bytes& b, const char* sig) {
    for (int i = 0; i < 4; ++i) b.push_back(std::uint8_t(sig[i]));
}
void appendS15(Bytes& b, double v) { appendU32(b, std::uint32_t(toS15(v))); }

Bytes xyzTag(const Xyz& xyz) {
    Bytes b;
    appendSig(b, "XYZ ");
    appendU32(b, 0);
    appendS15(b, xyz.x); appendS15(b, xyz.y); appendS15(b, xyz.z);
    return b;
}
Bytes mlucTag(const std::string& text) {
    Bytes b;
    appendSig(b, "mluc");
    appendU32(b, 0);
    appendU32(b, 1);            // one record
    appendU32(b, 12);           // record size
    b.push_back('e'); b.push_back('n'); b.push_back('U'); b.push_back('S');
    appendU32(b, std::uint32_t(text.size() * 2));
    appendU32(b, 28);           // offset of string data
    for (unsigned char ch : text) { b.push_back(0); b.push_back(ch); }
    return b;
}
Bytes trcTag(const TrcSpec& trc) {
    Bytes b;
    switch (trc.kind) {
        case TrcKind::Identity:
            appendSig(b, "curv"); appendU32(b, 0); appendU32(b, 0);
            break;
        case TrcKind::Gamma:
            appendSig(b, "curv"); appendU32(b, 0); appendU32(b, 1);
            appendU16(b, std::uint16_t(std::lround(
                             clampd(trc.gamma, 0, 255.99) * 256.0)));
            break;
        case TrcKind::Table: {
            appendSig(b, "curv"); appendU32(b, 0);
            appendU32(b, std::uint32_t(trc.table.size()));
            for (double v : trc.table)
                appendU16(b, std::uint16_t(std::lround(clamp01(v) * 65535.0)));
            break;
        }
        case TrcKind::SrgbParametric:
            // para, function type 3: Y=(aX+b)^g (X>=d), Y=cX (X<d)
            appendSig(b, "para"); appendU32(b, 0);
            appendU16(b, 3); appendU16(b, 0);
            appendS15(b, 2.4);
            appendS15(b, 1.0 / 1.055);
            appendS15(b, 0.055 / 1.055);
            appendS15(b, 1.0 / 12.92);
            appendS15(b, 0.04045);
            break;
    }
    return b;
}

// Bradford adaptation matrix from white `from` to white `to` (XYZ, Y=1).
color::Matrix3 bradfordMatrix(const Xyz& from, const Xyz& to) {
    color::Matrix3 m{};
    const double b[3][3] = {{0.8951, 0.2664, -0.1614},
                            {-0.7502, 1.7135, 0.0367},
                            {0.0389, -0.0685, 1.0296}};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m.m[i][j] = b[i][j];
    const Xyz cf = m.mul(from), ct = m.mul(to);
    color::Matrix3 diag{};
    diag.m[0][0] = ct.x / cf.x; diag.m[1][1] = ct.y / cf.y;
    diag.m[2][2] = ct.z / cf.z;
    const auto inv = m.inverse();
    color::Matrix3 out{};
    if (!inv) return out;
    // out = M^-1 * diag * M
    double tmp[3][3] = {};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            tmp[i][j] = diag.m[i][i] * m.m[i][j];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            double s = 0;
            for (int k = 0; k < 3; ++k) s += inv->m[i][k] * tmp[k][j];
            out.m[i][j] = s;
        }
    return out;
}
Xyz xyToXyzY1(const Xy& xy) {
    if (xy.y <= 0) return {0, 0, 0};
    return {xy.x / xy.y, 1.0, (1 - xy.x - xy.y) / xy.y};
}

// ------------------------------------------------------------- MD5 (RFC1321)
std::array<std::uint8_t, 16> md5(const std::uint8_t* data, std::size_t len) {
    static constexpr std::uint32_t kShift[64] = {
        7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
        5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
        4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
        6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
    std::uint32_t kTable[64];
    for (int i = 0; i < 64; ++i)
        kTable[i] = std::uint32_t(std::floor(
            std::abs(std::sin(double(i + 1))) * 4294967296.0));
    Bytes msg(data, data + len);
    const std::uint64_t bitLen = std::uint64_t(len) * 8;
    msg.push_back(0x80);
    while (msg.size() % 64 != 56) msg.push_back(0);
    for (int i = 0; i < 8; ++i) msg.push_back(std::uint8_t(bitLen >> (8 * i)));
    std::uint32_t a0 = 0x67452301, b0 = 0xefcdab89, c0 = 0x98badcfe,
                  d0 = 0x10325476;
    auto rotl = [](std::uint32_t x, std::uint32_t s) {
        return (x << s) | (x >> (32 - s));
    };
    for (std::size_t chunk = 0; chunk < msg.size(); chunk += 64) {
        std::uint32_t w[16];
        for (int i = 0; i < 16; ++i)
            w[i] = std::uint32_t(msg[chunk + 4 * i]) |
                   (std::uint32_t(msg[chunk + 4 * i + 1]) << 8) |
                   (std::uint32_t(msg[chunk + 4 * i + 2]) << 16) |
                   (std::uint32_t(msg[chunk + 4 * i + 3]) << 24);
        std::uint32_t a = a0, b = b0, c = c0, d = d0;
        for (int i = 0; i < 64; ++i) {
            std::uint32_t f;
            int g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) % 16; }
            else { f = c ^ (b | ~d); g = (7 * i) % 16; }
            f = f + a + kTable[i] + w[g];
            a = d; d = c; c = b;
            b = b + rotl(f, kShift[i]);
        }
        a0 += a; b0 += b; c0 += c; d0 += d;
    }
    std::array<std::uint8_t, 16> digest{};
    const std::uint32_t regs[4] = {a0, b0, c0, d0};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            digest[4 * i + j] = std::uint8_t(regs[i] >> (8 * j));
    return digest;
}

std::optional<Xyz> parseXyzTag(const Bytes& b, const IccTagInfo& tag) {
    if (tag.size < 20 || tag.offset + 20 > b.size()) return std::nullopt;
    return Xyz{fromS15(std::int32_t(getU32(b, tag.offset + 8))),
               fromS15(std::int32_t(getU32(b, tag.offset + 12))),
               fromS15(std::int32_t(getU32(b, tag.offset + 16)))};
}
std::string parseMluc(const Bytes& b, const IccTagInfo& tag) {
    const std::size_t o = tag.offset;
    if (tag.typeSignature == "text") {
        if (tag.size <= 8 || o + tag.size > b.size()) return "";
        std::string s(reinterpret_cast<const char*>(&b[o + 8]), tag.size - 8);
        while (!s.empty() && s.back() == '\0') s.pop_back();
        return s;
    }
    if (tag.typeSignature != "mluc" || tag.size < 28 || o + 28 > b.size())
        return "";
    const std::uint32_t count = getU32(b, o + 8);
    if (count == 0) return "";
    const std::uint32_t len = getU32(b, o + 16 + 4);
    const std::uint32_t off = getU32(b, o + 16 + 8);
    if (o + off + len > b.size()) return "";
    std::string s;
    for (std::uint32_t i = 0; i + 1 < len; i += 2) {
        const std::uint16_t cp = getU16(b, o + off + i);
        s += cp < 128 ? static_cast<char>(cp) : '?';
    }
    return s;
}
std::optional<TrcSpec> parseTrc(const Bytes& b, const IccTagInfo& tag) {
    const std::size_t o = tag.offset;
    if (o + tag.size > b.size() || tag.size < 12) return std::nullopt;
    TrcSpec trc;
    if (tag.typeSignature == "curv") {
        const std::uint32_t count = getU32(b, o + 8);
        if (count == 0) { trc.kind = TrcKind::Identity; return trc; }
        if (count == 1) {
            if (tag.size < 14) return std::nullopt;
            trc.kind = TrcKind::Gamma;
            trc.gamma = getU16(b, o + 12) / 256.0;
            return trc;
        }
        if (tag.size < 12 + count * 2) return std::nullopt;
        trc.kind = TrcKind::Table;
        for (std::uint32_t i = 0; i < count; ++i)
            trc.table.push_back(getU16(b, o + 12 + 2 * i) / 65535.0);
        return trc;
    }
    if (tag.typeSignature == "para") {
        const std::uint16_t fn = getU16(b, o + 8);
        auto param = [&](int i) {
            return fromS15(std::int32_t(getU32(b, o + 12 + 4 * i)));
        };
        // Normalise supported parametric forms into a dense table so the
        // rest of the pipeline has one representation (sRGB form kept exact
        // when it matches the canonical parameters).
        if (fn == 3 && tag.size >= 32) {
            const double g = param(0), a = param(1), bb = param(2),
                         c = param(3), d = param(4);
            if (std::abs(g - 2.4) < 0.01 && std::abs(a - 1.0 / 1.055) < 0.01) {
                trc.kind = TrcKind::SrgbParametric;
                return trc;
            }
            trc.kind = TrcKind::Table;
            for (int i = 0; i <= 256; ++i) {
                const double x = i / 256.0;
                trc.table.push_back(clamp01(x >= d ? std::pow(a * x + bb, g)
                                                   : c * x));
            }
            return trc;
        }
        const int nParams = fn == 0 ? 1 : fn == 1 ? 3 : fn == 2 ? 4 : 7;
        if (tag.size < std::size_t(12 + 4 * nParams)) return std::nullopt;
        trc.kind = TrcKind::Table;
        for (int i = 0; i <= 256; ++i) {
            const double x = i / 256.0;
            double y = x;
            if (fn == 0) y = std::pow(x, param(0));
            else if (fn == 1) y = x >= -param(2) / param(1)
                                      ? std::pow(param(1) * x + param(2), param(0))
                                      : 0.0;
            else if (fn == 2) y = x >= -param(2) / param(1)
                                      ? std::pow(param(1) * x + param(2), param(0)) + param(3)
                                      : param(3);
            else if (fn == 4) y = x >= param(6)
                                      ? std::pow(param(1) * x + param(2), param(0)) + param(5)
                                      : param(3) * x + param(4);
            trc.table.push_back(clamp01(y));
        }
        return trc;
    }
    return std::nullopt;
}
} // namespace

const char* renderingIntent6Name(RenderingIntent6 i) {
    switch (i) {
        case RenderingIntent6::Perceptual: return "perceptual";
        case RenderingIntent6::RelativeColorimetric: return "relative colorimetric";
        case RenderingIntent6::Saturation: return "saturation";
        case RenderingIntent6::AbsoluteColorimetric: return "absolute colorimetric";
    }
    return "relative colorimetric";
}
std::optional<RenderingIntent6> renderingIntent6FromName(const std::string& n) {
    std::string s;
    for (char ch : n) s += static_cast<char>(std::tolower((unsigned char)ch));
    if (s == "perceptual") return RenderingIntent6::Perceptual;
    if (s.rfind("relative", 0) == 0) return RenderingIntent6::RelativeColorimetric;
    if (s == "saturation") return RenderingIntent6::Saturation;
    if (s.rfind("absolute", 0) == 0) return RenderingIntent6::AbsoluteColorimetric;
    return std::nullopt;
}

double TrcSpec::decode(double device) const {
    const double x = clamp01(std::isfinite(device) ? device : 0.0);
    switch (kind) {
        case TrcKind::Identity: return x;
        case TrcKind::Gamma: return std::pow(x, gamma > 0 ? gamma : 1.0);
        case TrcKind::SrgbParametric: return color::srgbDecode(x);
        case TrcKind::Table: {
            if (table.empty()) return x;
            if (table.size() == 1) return table[0];
            const double pos = x * (table.size() - 1);
            const std::size_t i = std::min<std::size_t>(
                static_cast<std::size_t>(pos), table.size() - 2);
            const double t = pos - double(i);
            return table[i] + (table[i + 1] - table[i]) * t;
        }
    }
    return x;
}
double TrcSpec::encode(double linear) const {
    const double y = clamp01(std::isfinite(linear) ? linear : 0.0);
    if (kind == TrcKind::SrgbParametric) return color::srgbEncode(y);
    if (kind == TrcKind::Gamma && gamma > 0) return std::pow(y, 1.0 / gamma);
    if (kind == TrcKind::Identity) return y;
    double lo = 0, hi = 1; // monotone table assumed; bisection is robust
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (decode(mid) < y) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}

Bytes buildIccProfile(const RgbSpace& space, const IccBuildOptions& opts) {
    const Xyz white = xyToXyzY1(space.white);
    const Xyz d50 = color::whiteXyz(color::WhitePoint::D50);
    const color::Matrix3 adapt = bradfordMatrix(white, d50);
    const color::Matrix3 rgb2xyz = color::rgbToXyzMatrix(space);
    // PCS primaries = columns of adapted RGB->XYZ matrix.
    auto column = [&](int c) {
        return adapt.mul(Xyz{rgb2xyz.m[0][c], rgb2xyz.m[1][c], rgb2xyz.m[2][c]});
    };
    struct Tag { const char* sig; Bytes data; };
    std::vector<Tag> tags;
    tags.push_back({"desc", mlucTag(opts.description)});
    tags.push_back({"cprt", mlucTag(opts.copyright)});
    tags.push_back({"wtpt", xyzTag(d50)});
    if (opts.includeBlackPoint) tags.push_back({"bkpt", xyzTag({0, 0, 0})});
    tags.push_back({"rXYZ", xyzTag(column(0))});
    tags.push_back({"gXYZ", xyzTag(column(1))});
    tags.push_back({"bXYZ", xyzTag(column(2))});
    const Bytes trc = trcTag(opts.trc);
    tags.push_back({"rTRC", trc});
    tags.push_back({"gTRC", trc});
    tags.push_back({"bTRC", trc});
    { // chad: chromatic adaptation matrix (s15Fixed16 array)
        Bytes b;
        appendSig(b, "sf32");
        appendU32(b, 0);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) appendS15(b, adapt.m[i][j]);
        tags.push_back({"chad", std::move(b)});
    }
    const std::size_t headerSize = 128;
    const std::size_t tableSize = 4 + tags.size() * 12;
    std::size_t offset = headerSize + tableSize;
    std::vector<std::size_t> offsets;
    for (const auto& t : tags) {
        if (offset % 4) offset += 4 - offset % 4;
        offsets.push_back(offset);
        offset += t.data.size();
    }
    Bytes out(offset, 0);
    putU32(out, 0, std::uint32_t(out.size()));
    putSig(out, 4, "LUMN");                    // preferred CMM
    putU32(out, 8, 0x04300000);                // version 4.3.0
    putSig(out, 12, "mntr");
    putSig(out, 16, "RGB ");
    putSig(out, 20, "XYZ ");
    putU16(out, 24, std::uint16_t(opts.year));
    putU16(out, 26, std::uint16_t(opts.month));
    putU16(out, 28, std::uint16_t(opts.day));
    putU16(out, 30, std::uint16_t(opts.hour));
    putU16(out, 32, std::uint16_t(opts.minute));
    putU16(out, 34, std::uint16_t(opts.second));
    putSig(out, 36, "acsp");
    // platform (40), flags (44), manufacturer (48), model (52), attributes
    // (56..63) left zero.
    putSig(out, 48, "LUMN");
    putU32(out, 64, std::uint32_t(opts.intent));
    // PCS illuminant D50 at 68: Xn=0.9642 Yn=1 Zn=0.8249 (ICC values).
    putU32(out, 68, std::uint32_t(toS15(0.9642)));
    putU32(out, 72, std::uint32_t(toS15(1.0)));
    putU32(out, 76, std::uint32_t(toS15(0.8249)));
    putSig(out, 80, "LUMN");                   // creator
    // profile ID (84..99) stamped below; reserved (100..127) zero.
    putU32(out, 128, std::uint32_t(tags.size()));
    for (std::size_t i = 0; i < tags.size(); ++i) {
        const std::size_t e = 132 + i * 12;
        putSig(out, e, tags[i].sig);
        putU32(out, e + 4, std::uint32_t(offsets[i]));
        putU32(out, e + 8, std::uint32_t(tags[i].data.size()));
        std::memcpy(&out[offsets[i]], tags[i].data.data(), tags[i].data.size());
    }
    stampIccProfileId(out);
    return out;
}

Bytes iccProfileSrgb() {
    IccBuildOptions o; o.description = "LUMEN sRGB";
    return buildIccProfile(color::srgbSpace(), o);
}
Bytes iccProfileDisplayP3() {
    IccBuildOptions o; o.description = "LUMEN Display P3";
    return buildIccProfile(color::displayP3Space(), o);
}
Bytes iccProfileRec2020() {
    IccBuildOptions o; o.description = "LUMEN Rec.2020";
    o.trc.kind = TrcKind::Gamma; o.trc.gamma = 2.4;
    return buildIccProfile(color::rec2020Space(), o);
}
Bytes iccProfileAdobeRgb() {
    IccBuildOptions o; o.description = "LUMEN Adobe RGB (1998)";
    o.trc.kind = TrcKind::Gamma; o.trc.gamma = 2.2;
    return buildIccProfile(color::adobeRgbSpace(), o);
}

bool IccProfileInfo::hasTag(const std::string& sig) const {
    for (const auto& t : tags) if (t.signature == sig) return true;
    return false;
}

IccProfileInfo parseIccProfile(const Bytes& b) {
    IccProfileInfo info;
    if (b.size() < 132) { info.issues.push_back("profile too small"); return info; }
    info.declaredSize = getU32(b, 0);
    if (info.declaredSize != b.size())
        info.issues.push_back("declared size differs from byte count");
    if (getSig(b, 36) != "acsp") info.issues.push_back("missing 'acsp' signature");
    const std::uint32_t ver = getU32(b, 8);
    info.version = std::to_string(ver >> 24) + "." +
                   std::to_string((ver >> 20) & 0xF) + "." +
                   std::to_string((ver >> 16) & 0xF);
    info.deviceClass = getSig(b, 12);
    info.colorSpace = getSig(b, 16);
    info.pcs = getSig(b, 20);
    const std::uint32_t intent = getU32(b, 64);
    info.intent = intent <= 3 ? RenderingIntent6(intent)
                              : RenderingIntent6::RelativeColorimetric;
    if (intent > 3) info.issues.push_back("rendering intent out of range");
    for (int i = 0; i < 16; ++i) info.profileId[i] = b[84 + i];
    info.profileIdIsZero =
        std::all_of(info.profileId.begin(), info.profileId.end(),
                    [](std::uint8_t v) { return v == 0; });
    const std::uint32_t count = getU32(b, 128);
    if (132 + std::size_t(count) * 12 > b.size()) {
        info.issues.push_back("tag table overruns profile");
        return info;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t e = 132 + i * 12;
        IccTagInfo tag;
        tag.signature = getSig(b, e);
        tag.offset = getU32(b, e + 4);
        tag.size = getU32(b, e + 8);
        if (std::size_t(tag.offset) + tag.size > b.size() || tag.size < 8) {
            info.issues.push_back("tag '" + tag.signature + "' out of bounds");
            continue;
        }
        tag.typeSignature = getSig(b, tag.offset);
        info.tags.push_back(tag);
    }
    auto find = [&](const char* sig) -> const IccTagInfo* {
        for (const auto& t : info.tags) if (t.signature == sig) return &t;
        return nullptr;
    };
    if (const auto* t = find("desc")) info.description = parseMluc(b, *t);
    if (const auto* t = find("cprt")) info.copyright = parseMluc(b, *t);
    if (const auto* t = find("wtpt"))
        if (auto v = parseXyzTag(b, *t)) info.mediaWhite = *v;
    if (const auto* t = find("bkpt")) info.blackPoint = parseXyzTag(b, *t);
    if (const auto* t = find("rXYZ")) info.redPrimary = parseXyzTag(b, *t);
    if (const auto* t = find("gXYZ")) info.greenPrimary = parseXyzTag(b, *t);
    if (const auto* t = find("bXYZ")) info.bluePrimary = parseXyzTag(b, *t);
    if (const auto* t = find("rTRC")) info.redTrc = parseTrc(b, *t);
    if (const auto* t = find("gTRC")) info.greenTrc = parseTrc(b, *t);
    if (const auto* t = find("bTRC")) info.blueTrc = parseTrc(b, *t);
    if (info.deviceClass == "mntr" && info.colorSpace == "RGB ") {
        for (const char* req : {"desc", "wtpt", "rXYZ", "gXYZ", "bXYZ",
                                "rTRC", "gTRC", "bTRC"})
            if (!info.hasTag(req))
                info.issues.push_back(std::string("missing required tag ") + req);
    }
    info.valid = getSig(b, 36) == "acsp" && !info.tags.empty();
    return info;
}

std::array<std::uint8_t, 16> iccProfileId(const Bytes& bytes) {
    if (bytes.size() < 128) return {};
    Bytes copy = bytes;
    for (int i = 44; i < 48; ++i) copy[i] = 0;   // flags
    for (int i = 64; i < 68; ++i) copy[i] = 0;   // rendering intent
    for (int i = 84; i < 100; ++i) copy[i] = 0;  // profile ID
    return md5(copy.data(), copy.size());
}
std::string iccProfileIdHex(const Bytes& bytes) {
    const auto id = iccProfileId(bytes);
    static const char* hex = "0123456789abcdef";
    std::string s;
    for (std::uint8_t v : id) { s += hex[v >> 4]; s += hex[v & 0xF]; }
    return s;
}
bool stampIccProfileId(Bytes& bytes) {
    if (bytes.size() < 128) return false;
    const auto id = iccProfileId(bytes);
    for (int i = 0; i < 16; ++i) bytes[84 + i] = id[i];
    return true;
}

namespace {
bool matrixFromInfo(const IccProfileInfo& info, color::Matrix3& m) {
    if (!info.redPrimary || !info.greenPrimary || !info.bluePrimary)
        return false;
    const Xyz cols[3] = {*info.redPrimary, *info.greenPrimary, *info.bluePrimary};
    for (int r = 0; r < 3; ++r) {
        m.m[r][0] = r == 0 ? cols[0].x : r == 1 ? cols[0].y : cols[0].z;
        m.m[r][1] = r == 0 ? cols[1].x : r == 1 ? cols[1].y : cols[1].z;
        m.m[r][2] = r == 0 ? cols[2].x : r == 1 ? cols[2].y : cols[2].z;
    }
    return true;
}
} // namespace

std::optional<Xyz> iccRgbToXyz(const IccProfileInfo& info,
                               const std::array<double, 3>& deviceRgb) {
    color::Matrix3 m{};
    if (!matrixFromInfo(info, m) || !info.redTrc || !info.greenTrc ||
        !info.blueTrc) return std::nullopt;
    const LinearRgb lin{info.redTrc->decode(deviceRgb[0]),
                        info.greenTrc->decode(deviceRgb[1]),
                        info.blueTrc->decode(deviceRgb[2])};
    return m.mul(Xyz{lin.r, lin.g, lin.b});
}
std::optional<std::array<double, 3>> iccXyzToRgb(const IccProfileInfo& info,
                                                 const Xyz& pcsXyz) {
    color::Matrix3 m{};
    if (!matrixFromInfo(info, m) || !info.redTrc || !info.greenTrc ||
        !info.blueTrc) return std::nullopt;
    const auto inv = m.inverse();
    if (!inv) return std::nullopt;
    const Xyz linXyz = inv->mul(pcsXyz);
    const LinearRgb lin{linXyz.x, linXyz.y, linXyz.z};
    // Encode without clamping sign away: clamp only for the TRC domain but
    // report out-of-gamut via the linear sign/magnitude preserved below.
    auto enc = [](const TrcSpec& trc, double v) {
        if (v < 0) return -trc.encode(-v);
        if (v > 1) return 1.0 + trc.encode(std::min(v - 1.0, 1.0)) * 0.0 +
                             (v - 1.0); // linear extrapolation marker
        return trc.encode(v);
    };
    return std::array<double, 3>{enc(*info.redTrc, lin.r),
                                 enc(*info.greenTrc, lin.g),
                                 enc(*info.blueTrc, lin.b)};
}

std::optional<RgbSpace> iccToRgbSpace(const IccProfileInfo& info,
                                      const Bytes& bytes) {
    color::Matrix3 m{};
    if (!matrixFromInfo(info, m)) return std::nullopt;
    // Undo chromatic adaptation if a chad tag exists.
    for (const auto& tag : info.tags) {
        if (tag.signature == "chad" && tag.size >= 44 &&
            std::size_t(tag.offset) + 44 <= bytes.size()) {
            color::Matrix3 chad{};
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    chad.m[i][j] = fromS15(std::int32_t(
                        getU32(bytes, tag.offset + 8 + 4 * (3 * i + j))));
            if (const auto inv = chad.inverse()) {
                color::Matrix3 un{};
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) {
                        double s = 0;
                        for (int k = 0; k < 3; ++k) s += inv->m[i][k] * m.m[k][j];
                        un.m[i][j] = s;
                    }
                m = un;
            }
            break;
        }
    }
    auto colXy = [&](int c) -> std::optional<Xy> {
        const Xyz xyz{m.m[0][c], m.m[1][c], m.m[2][c]};
        return color::xyzToXy(xyz);
    };
    const auto r = colXy(0), g = colXy(1), b = colXy(2);
    const Xyz white{m.m[0][0] + m.m[0][1] + m.m[0][2],
                    m.m[1][0] + m.m[1][1] + m.m[1][2],
                    m.m[2][0] + m.m[2][1] + m.m[2][2]};
    const auto w = color::xyzToXy(white);
    if (!r || !g || !b || !w) return std::nullopt;
    RgbSpace space;
    space.red = *r; space.green = *g; space.blue = *b; space.white = *w;
    space.name = "ICC profile";
    return space;
}

} // namespace lumen::color6
