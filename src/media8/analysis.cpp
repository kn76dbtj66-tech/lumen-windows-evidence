#include "lumen/media8/analysis.hpp"
#include <bit>
#include "lumen/media8/restoration.hpp"  // detailScore
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <numeric>
#include <set>

namespace lumen::media8 {
namespace {
using ledvideo::Frame;
bool sameSize(const Frame& a, const Frame& b) {
    return a.valid() && a.width() == b.width() && a.height() == b.height();
}
} // namespace

std::vector<double> lumaHistogram(const Frame& f, int bins) {
    if (!f.valid()) return {};
    bins = std::clamp(bins, 2, 256);
    std::vector<double> hist(std::size_t(bins), 0);
    for (const auto& p : f.pixels()) {
        int bin = std::min(bins - 1, int(p.luminance() * bins));
        hist[std::size_t(bin)] += 1.0;
    }
    for (double& v : hist) v /= double(f.pixelCount());
    return hist;
}

double meanAbsDifference(const Frame& a, const Frame& b) {
    if (!sameSize(a, b)) return -1;
    double sum = 0;
    for (std::size_t i = 0; i < a.pixelCount(); ++i) {
        const auto& p = a.pixels()[i];
        const auto& q = b.pixels()[i];
        sum += std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b);
    }
    return sum / (3.0 * double(a.pixelCount()));
}

double histogramDistance(const Frame& a, const Frame& b, int bins) {
    auto ha = lumaHistogram(a, bins), hb = lumaHistogram(b, bins);
    if (ha.empty() || ha.size() != hb.size()) return -1;
    double intersection = 0;
    for (std::size_t i = 0; i < ha.size(); ++i)
        intersection += std::min(ha[i], hb[i]);
    return std::clamp(1.0 - intersection, 0.0, 1.0);
}

std::vector<double> sceneScores(const std::vector<Frame>& frames) {
    std::vector<double> scores;
    if (frames.size() < 2) return scores;
    scores.reserve(frames.size() - 1);
    for (std::size_t i = 1; i < frames.size(); ++i) {
        double hd = histogramDistance(frames[i - 1], frames[i]);
        double mad = meanAbsDifference(frames[i - 1], frames[i]);
        scores.push_back(hd < 0 || mad < 0
                             ? 1.0
                             : 0.5 * hd + 0.5 * (mad / 255.0));
    }
    return scores;
}

std::vector<SceneCut> detectSceneCuts(const std::vector<Frame>& frames,
                                      double minScore, std::size_t minSceneLen,
                                      double sigmaK) {
    std::vector<SceneCut> cuts;
    auto scores = sceneScores(frames);
    if (scores.empty()) return cuts;
    double mean = std::accumulate(scores.begin(), scores.end(), 0.0) / scores.size();
    double var = 0;
    for (double s : scores) var += (s - mean) * (s - mean);
    double stddev = std::sqrt(var / scores.size());
    double threshold = std::max(minScore, mean + sigmaK * stddev);
    std::size_t lastCut = 0;
    for (std::size_t i = 0; i < scores.size(); ++i) {
        std::size_t frameIndex = i + 1;
        if (scores[i] > threshold && frameIndex - lastCut >= std::max<std::size_t>(1, minSceneLen)) {
            cuts.push_back({frameIndex, std::clamp(scores[i], 0.0, 1.0)});
            lastCut = frameIndex;
        }
    }
    return cuts;
}

std::vector<Scene> segmentScenes(const std::vector<Frame>& frames,
                                 const std::vector<SceneCut>& cuts) {
    std::vector<Scene> scenes;
    if (frames.empty()) return scenes;
    std::vector<std::size_t> starts{0};
    for (const auto& c : cuts)
        if (c.frameIndex > 0 && c.frameIndex < frames.size())
            starts.push_back(c.frameIndex);
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    for (std::size_t s = 0; s < starts.size(); ++s) {
        Scene scene;
        scene.start = starts[s];
        scene.end = s + 1 < starts.size() ? starts[s + 1] : frames.size();
        scene.representative = scene.start;
        double best = -1;
        for (std::size_t i = scene.start; i < scene.end; ++i) {
            double d = detailScore(frames[i]);
            if (d > best) { best = d; scene.representative = i; }
        }
        scenes.push_back(scene);
    }
    return scenes;
}

std::vector<std::size_t> selectKeyframes(const std::vector<Frame>& frames,
                                         std::size_t count, std::size_t minGap) {
    std::vector<std::size_t> picked;
    if (frames.empty() || count == 0) return picked;
    std::vector<double> sharp(frames.size());
    double maxSharp = 0;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        sharp[i] = std::sqrt(detailScore(frames[i]));
        maxSharp = std::max(maxSharp, sharp[i]);
    }
    auto sharp01 = [&](std::size_t i) {
        return maxSharp > 0 ? sharp[i] / maxSharp : 0.5;
    };
    while (picked.size() < count) {
        double bestScore = -1;
        std::size_t bestIdx = frames.size();
        for (std::size_t i = 0; i < frames.size(); ++i) {
            bool tooClose = false;
            for (std::size_t p : picked)
                if (i >= p ? i - p < minGap : p - i < minGap) tooClose = true;
            if (tooClose) continue;
            double diversity = 1.0;
            for (std::size_t p : picked)
                diversity = std::min(diversity,
                                     std::max(0.0, histogramDistance(frames[i], frames[p])));
            double score = (0.25 + 0.75 * sharp01(i)) *
                           (picked.empty() ? 1.0 : 0.15 + 0.85 * diversity);
            if (score > bestScore) { bestScore = score; bestIdx = i; }
        }
        if (bestIdx == frames.size()) break;
        picked.push_back(bestIdx);
    }
    std::sort(picked.begin(), picked.end());
    return picked;
}

std::uint64_t perceptualHash(const Frame& f) {
    if (!f.valid()) return 0;
    Frame small = f.scaled(9, 8);
    std::uint64_t hash = 0;
    int bit = 0;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
            if (small.at(x, y)->luminance() > small.at(x + 1, y)->luminance())
                hash |= (std::uint64_t(1) << bit);
            ++bit;
        }
    return hash;
}

int hammingDistance(std::uint64_t a, std::uint64_t b) {
    return std::popcount(a ^ b);
}

std::vector<std::vector<std::size_t>> clusterDuplicates(
    const std::vector<Frame>& frames, int maxDistance) {
    std::vector<std::uint64_t> hashes(frames.size());
    for (std::size_t i = 0; i < frames.size(); ++i) hashes[i] = perceptualHash(frames[i]);
    std::vector<std::size_t> parent(frames.size());
    std::iota(parent.begin(), parent.end(), 0);
    std::function<std::size_t(std::size_t)> find = [&](std::size_t i) {
        return parent[i] == i ? i : parent[i] = find(parent[i]);
    };
    for (std::size_t i = 0; i < frames.size(); ++i)
        for (std::size_t j = i + 1; j < frames.size(); ++j)
            if (frames[i].valid() && frames[j].valid() &&
                hammingDistance(hashes[i], hashes[j]) <= maxDistance)
                parent[find(i)] = find(j);
    std::map<std::size_t, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < frames.size(); ++i) groups[find(i)].push_back(i);
    std::vector<std::vector<std::size_t>> out;
    for (auto& [root, members] : groups)
        if (members.size() >= 2) out.push_back(members);
    std::sort(out.begin(), out.end(),
              [](const auto& a, const auto& b) { return a.front() < b.front(); });
    return out;
}

std::uint64_t sequenceFingerprint(const std::vector<Frame>& frames) {
    std::uint64_t hash = 1469598103934665603ULL;  // FNV-1a offset basis
    for (const auto& f : frames) {
        std::uint64_t h = perceptualHash(f);
        for (int i = 0; i < 8; ++i) {
            hash ^= (h >> (8 * i)) & 0xff;
            hash *= 1099511628211ULL;
        }
    }
    return hash;
}

std::string fingerprintHex(std::uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)v);
    return buf;
}

double psnrDb(const Frame& a, const Frame& b) {
    if (!sameSize(a, b)) return -1;
    double mse = 0;
    for (std::size_t i = 0; i < a.pixelCount(); ++i) {
        const auto& p = a.pixels()[i];
        const auto& q = b.pixels()[i];
        mse += std::pow(p.r - q.r, 2) + std::pow(p.g - q.g, 2) + std::pow(p.b - q.b, 2);
    }
    mse /= 3.0 * double(a.pixelCount());
    if (mse <= 0) return 1e9;
    return 10 * std::log10(255.0 * 255.0 / mse);
}

double ssimLite(const Frame& a, const Frame& b) {
    if (!sameSize(a, b)) return -2;
    double ma = 0, mb = 0;
    for (std::size_t i = 0; i < a.pixelCount(); ++i) {
        ma += a.pixels()[i].luminance();
        mb += b.pixels()[i].luminance();
    }
    ma /= double(a.pixelCount());
    mb /= double(b.pixelCount());
    double va = 0, vb = 0, cov = 0;
    for (std::size_t i = 0; i < a.pixelCount(); ++i) {
        double da = a.pixels()[i].luminance() - ma;
        double db = b.pixels()[i].luminance() - mb;
        va += da * da; vb += db * db; cov += da * db;
    }
    va /= double(a.pixelCount());
    vb /= double(b.pixelCount());
    cov /= double(a.pixelCount());
    const double c1 = 0.01 * 0.01, c2 = 0.03 * 0.03;
    double num = (2 * ma * mb + c1) * (2 * cov + c2);
    double den = (ma * ma + mb * mb + c1) * (va + vb + c2);
    return den > 0 ? std::clamp(num / den, -1.0, 1.0) : 1.0;
}

ContactSheet planContactSheet(std::size_t count, double cellAspect, int maxW,
                              int cellW, int gapPx) {
    ContactSheet sheet;
    if (count == 0 || cellAspect <= 0 || maxW <= 0 || cellW <= 0) return sheet;
    gapPx = std::max(0, gapPx);
    cellW = std::min(cellW, maxW);
    int cols = std::max(1, (maxW + gapPx) / (cellW + gapPx));
    cols = std::min(cols, int(count));
    int cellH = std::max(1, int(std::lround(cellW / cellAspect)));
    int rows = int((count + cols - 1) / cols);
    sheet.cols = cols; sheet.rows = rows; sheet.cellW = cellW;
    sheet.cellH = cellH; sheet.gapPx = gapPx;
    sheet.sheetW = cols * cellW + (cols - 1) * gapPx;
    sheet.sheetH = rows * cellH + (rows - 1) * gapPx;
    for (std::size_t i = 0; i < count; ++i) {
        int col = int(i) % cols, row = int(i) / cols;
        sheet.cells.push_back({col * (cellW + gapPx), row * (cellH + gapPx),
                               cellW, cellH});
    }
    return sheet;
}

Frame renderContactSheet(const std::vector<Frame>& frames,
                         const ContactSheet& sheet, ledvideo::Pixel background) {
    if (sheet.sheetW <= 0 || sheet.sheetH <= 0) return {};
    Frame out(sheet.sheetW, sheet.sheetH, background);
    std::size_t n = std::min(frames.size(), sheet.cells.size());
    for (std::size_t i = 0; i < n; ++i)
        if (frames[i].valid())
            out.blit(frames[i], sheet.cells[i], {}, ledvideo::FitMode::Cover);
    return out;
}

std::vector<double> thumbnailTimestamps(double durationSec, std::size_t count,
                                        double inset01) {
    std::vector<double> out;
    if (durationSec <= 0 || count == 0) return out;
    double inset = std::clamp(inset01, 0.0, 0.49) * durationSec;
    for (std::size_t i = 0; i < count; ++i) {
        double t = count == 1 ? durationSec / 2
                              : inset + (durationSec - 2 * inset) * double(i) /
                                            double(count - 1);
        out.push_back(t);
    }
    return out;
}

} // namespace lumen::media8
