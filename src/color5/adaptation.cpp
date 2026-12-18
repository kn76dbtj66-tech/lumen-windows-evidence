// LUMEN color5 — chromatic adaptation implementation. Demo mode only.
#include "lumen/color5/adaptation.hpp"

#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::color5 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char ch) { return std::tolower(ch); });
    return s;
}
double clamp01(double v) { return color::clamp01(v); }
bool finite3(const Xyz& v) { return v.isFinite(); }

Matrix3 mat(const double (&rows)[3][3]) {
    Matrix3 m;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m.m[i][j] = rows[i][j];
    return m;
}
Matrix3 mulMat(const Matrix3& a, const Matrix3& b) {
    Matrix3 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            double s = 0;
            for (int k = 0; k < 3; ++k) s += a.m[i][k] * b.m[k][j];
            r.m[i][j] = s;
        }
    return r;
}
Matrix3 identity() {
    Matrix3 m;
    m.m[0][0] = m.m[1][1] = m.m[2][2] = 1.0;
    return m;
}

} // namespace

const char* catModelName(CatModel m) {
    switch (m) {
        case CatModel::XyzScaling: return "XYZ scaling";
        case CatModel::VonKriesHpe: return "von Kries (HPE)";
        case CatModel::Bradford: return "Bradford";
        case CatModel::Cat02: return "CAT02";
        case CatModel::Cat16: return "CAT16";
    }
    return "unknown";
}

std::optional<CatModel> catModelFromName(const std::string& name) {
    const std::string n = lower(name);
    if (n.find("cat16") != std::string::npos) return CatModel::Cat16;
    if (n.find("cat02") != std::string::npos) return CatModel::Cat02;
    if (n.find("bradford") != std::string::npos) return CatModel::Bradford;
    if (n.find("kries") != std::string::npos || n.find("hpe") != std::string::npos)
        return CatModel::VonKriesHpe;
    if (n.find("xyz") != std::string::npos) return CatModel::XyzScaling;
    return std::nullopt;
}

Matrix3 catMatrix(CatModel m) {
    switch (m) {
        case CatModel::XyzScaling: return identity();
        case CatModel::VonKriesHpe: {
            static const double r[3][3] = {{0.40024, 0.70760, -0.08081},
                                           {-0.22630, 1.16532, 0.04570},
                                           {0.0, 0.0, 0.91822}};
            return mat(r);
        }
        case CatModel::Bradford: {
            static const double r[3][3] = {{0.89510, 0.26640, -0.16140},
                                           {-0.75020, 1.71350, 0.03670},
                                           {0.03890, -0.06850, 1.02960}};
            return mat(r);
        }
        case CatModel::Cat02: {
            static const double r[3][3] = {{0.73280, 0.42960, -0.16240},
                                           {-0.70360, 1.69750, 0.00610},
                                           {0.00300, 0.01360, 0.98340}};
            return mat(r);
        }
        case CatModel::Cat16: {
            static const double r[3][3] = {{0.401288, 0.650173, -0.051461},
                                           {-0.250268, 1.204414, 0.045854},
                                           {-0.002079, 0.048952, 0.953127}};
            return mat(r);
        }
    }
    return identity();
}

Matrix3 chromaticAdaptationMatrix(const Xyz& srcWhite, const Xyz& dstWhite,
                                  CatModel model, double degree) {
    if (!finite3(srcWhite) || !finite3(dstWhite) || srcWhite.isBlack() ||
        dstWhite.isBlack())
        return identity();
    const Matrix3 m = catMatrix(model);
    const auto inv = m.inverse();
    if (!inv) return identity();
    const Xyz cs = m.mul(srcWhite);
    const Xyz cd = m.mul(dstWhite);
    const double src[3] = {cs.x, cs.y, cs.z};
    const double dst[3] = {cd.x, cd.y, cd.z};
    const double d = clamp01(degree);
    Matrix3 diag;
    for (int i = 0; i < 3; ++i) {
        if (std::abs(src[i]) < 1e-12) return identity();
        diag.m[i][i] = d * (dst[i] / src[i]) + (1.0 - d);
    }
    return mulMat(*inv, mulMat(diag, m));
}

Xyz adaptColor(const Xyz& xyz, const Xyz& srcWhite, const Xyz& dstWhite,
               CatModel model, double degree) {
    if (!finite3(xyz)) return xyz;
    return chromaticAdaptationMatrix(srcWhite, dstWhite, model, degree).mul(xyz);
}

Xyz adaptColor(const Xyz& xyz, WhitePoint from, WhitePoint to, CatModel model,
               double degree) {
    return adaptColor(xyz, color::whiteXyz(from), color::whiteXyz(to), model,
                      degree);
}

Srgb adaptSrgb(const Srgb& c, WhitePoint from, WhitePoint to, CatModel model,
               double degree) {
    const Xyz xyz = color::srgbToXyz(c);
    return color::xyzToSrgb(adaptColor(xyz, from, to, model, degree));
}

double degreeOfAdaptation(double adaptingLuminanceCdM2, Surround surround) {
    const double f = surround == Surround::Average ? 1.0
                     : surround == Surround::Dim   ? 0.9
                                                   : 0.8;
    const double la = std::max(0.0, adaptingLuminanceCdM2);
    const double d = f * (1.0 - (1.0 / 3.6) * std::exp((-la - 42.0) / 92.0));
    return clamp01(d);
}

IlluminantMix mixIlluminants(Xy a, Xy b, double fractionB,
                             double intensityRatioB) {
    IlluminantMix out;
    if (!a.isFinite() || !b.isFinite() || a.y <= 1e-9 || b.y <= 1e-9) return out;
    const double f = clamp01(fractionB);
    const double ratio = std::max(0.0, intensityRatioB);
    const double wa = 1.0 - f;
    const double wb = f * ratio;
    if (wa + wb <= 0) return out;
    const Xyz xa = color::XyY{a.x, a.y, wa}.toXyz();
    const Xyz xb = color::XyY{b.x, b.y, wb}.toXyz();
    const auto xy = color::xyzToXy(xa + xb);
    if (!xy) return out;
    out.xy = *xy;
    const auto cd = color::cctDuvFromXy(out.xy);
    out.kelvin = cd.kelvin;
    out.duv = cd.duv;
    out.valid = true;
    return out;
}

const char* illuminantEstimatorName(IlluminantEstimator e) {
    switch (e) {
        case IlluminantEstimator::GrayWorld: return "gray world";
        case IlluminantEstimator::WhitePatch: return "white patch";
        case IlluminantEstimator::ShadesOfGray: return "shades of gray";
    }
    return "unknown";
}

LinearRgb estimateIlluminant(const std::vector<Srgb>& pixels,
                             IlluminantEstimator method, double minkowskiP,
                             double whitePatchPercentile) {
    if (pixels.empty()) return {1, 1, 1};
    std::vector<std::array<double, 3>> lin;
    lin.reserve(pixels.size());
    for (const Srgb& p : pixels) {
        const LinearRgb l = p.clamped().toLinear();
        lin.push_back({l.r, l.g, l.b});
    }
    double est[3] = {0, 0, 0};
    if (method == IlluminantEstimator::WhitePatch) {
        const double pct = clamp01(whitePatchPercentile);
        for (int ch = 0; ch < 3; ++ch) {
            std::vector<double> vals;
            vals.reserve(lin.size());
            for (const auto& v : lin) vals.push_back(v[ch]);
            std::sort(vals.begin(), vals.end());
            const std::size_t idx = static_cast<std::size_t>(
                std::min<double>(vals.size() - 1, pct * (vals.size() - 1) + 0.5));
            est[ch] = vals[idx];
        }
    } else {
        const double p = method == IlluminantEstimator::GrayWorld
                             ? 1.0
                             : std::max(1.0, minkowskiP);
        for (const auto& v : lin)
            for (int ch = 0; ch < 3; ++ch) est[ch] += std::pow(v[ch], p);
        for (int ch = 0; ch < 3; ++ch)
            est[ch] = std::pow(est[ch] / static_cast<double>(lin.size()), 1.0 / p);
    }
    const double mx = std::max({est[0], est[1], est[2]});
    if (mx <= 1e-12) return {1, 1, 1};
    return {est[0] / mx, est[1] / mx, est[2] / mx};
}

LinearRgb whiteBalanceGains(const LinearRgb& illuminant, bool preserveLuminance) {
    const double in[3] = {illuminant.r, illuminant.g, illuminant.b};
    double raw[3];
    for (int i = 0; i < 3; ++i) raw[i] = in[i] > 1e-9 ? 1.0 / in[i] : 1.0;
    double norm;
    if (preserveLuminance) {
        norm = std::pow(raw[0] * raw[1] * raw[2], 1.0 / 3.0);
    } else {
        norm = std::min({raw[0], raw[1], raw[2]});
    }
    if (norm <= 0) return {1, 1, 1};
    return {raw[0] / norm, raw[1] / norm, raw[2] / norm};
}

LinearRgb applyWhiteBalanceLinear(const LinearRgb& lin, const LinearRgb& gains) {
    return lin * gains;
}

Srgb applyWhiteBalance(const Srgb& c, const LinearRgb& gains) {
    return Srgb::fromLinear(applyWhiteBalanceLinear(c.toLinear(), gains));
}

} // namespace lumen::color5
