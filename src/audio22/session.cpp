#include "lumen/audio22/session.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::audio22 {
namespace {
Vec22 standardise(const std::vector<double>& v, double& mean, double& sd) {
    mean = 0;
    for (double x : v) mean += x;
    mean = v.empty() ? 0 : mean / double(v.size());
    double var = 0;
    for (double x : v) var += (x - mean) * (x - mean);
    sd = v.empty() ? 1 : std::sqrt(var / double(v.size()));
    if (!(sd > 1e-12)) sd = 1.0;
    Vec22 out(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) out[i] = (v[i] - mean) / sd;
    return out;
}
double clamp01(double v) { return std::min(1.0, std::max(0.0, v)); }
}  // namespace

Session22Report Session22::analyze(std::span<const float> mono) const {
    Session22Report r;
    r.sampleRate = sampleRate_;
    if (sampleRate_ <= 0 || mono.empty()) {
        r.intents.push_back({"hold-safe", 1.0, "no usable input", true});
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    std::size_t cap = std::size_t(sampleRate_) * 4;
    std::size_t n = std::min(mono.size(), cap);
    r.samples = n;
    double sumSq = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double v = std::isfinite(mono[i]) ? double(mono[i]) : 0.0;
        sumSq += v * v;
        r.peak = std::max(r.peak, std::abs(v));
    }
    r.rms = std::sqrt(sumSq / double(n));

    const std::size_t frame = 512;
    std::size_t frames = n / frame;
    if (frames == 0) frames = 1;
    for (std::size_t f = 0; f < frames; ++f) {
        std::size_t begin = f * frame;
        std::size_t end = std::min(begin + frame, n);
        double sq = 0, peak = 0;
        int crossings = 0;
        for (std::size_t i = begin; i < end; ++i) {
            double v = std::isfinite(mono[i]) ? double(mono[i]) : 0.0;
            sq += v * v;
            peak = std::max(peak, std::abs(v));
            if (i > begin) {
                double prev = std::isfinite(mono[i - 1]) ? double(mono[i - 1]) : 0.0;
                if ((prev < 0 && v >= 0) || (prev >= 0 && v < 0)) ++crossings;
            }
        }
        double len = double(end - begin);
        double frameRms = std::sqrt(sq / len);
        r.frameDb.push_back(20.0 * std::log10(frameRms + 1e-12));
        r.frameZcr.push_back(crossings / len);
        r.frameCrest.push_back(frameRms > 1e-12 ? peak / frameRms : 0.0);
    }
    r.valid = true;

    double meanDb, sdDb, meanZcr, sdZcr, meanCrest, sdCrest;
    Vec22 zDb = standardise(r.frameDb, meanDb, sdDb);
    Vec22 zZcr = standardise(r.frameZcr, meanZcr, sdZcr);
    Vec22 zCrest = standardise(r.frameCrest, meanCrest, sdCrest);
    Matrix22 feats(frames);
    std::vector<Point22> cloud;
    for (std::size_t i = 0; i < frames; ++i) {
        feats[i] = {zDb[i], zZcr[i], zCrest[i]};
        cloud.push_back({zDb[i], zZcr[i]});
    }

    if (frames >= 2) {
        KdTree22 tree(feats);
        if (tree.valid())
            r.lastNeighbours = tree.knn(feats.back(), int(std::min<std::size_t>(4, frames)));
        auto hull = convexHull22(cloud);
        r.hullArea = std::abs(polygonSignedArea22(hull));
        r.mec = minEnclosingCircle22(cloud);
    }
    if (frames >= 8) {
        r.isolation = isolationForest22(feats, 100, 256, 22);
        if (r.isolation.valid) {
            for (int i = 0; i < int(frames); ++i)
                if (r.isolation.scores[i] > r.maxIsolation) {
                    r.maxIsolation = r.isolation.scores[i];
                    r.anomalyFrame = i;
                }
        }
        r.lof = localOutlierFactor22(feats, 5);
        if (r.lof.valid) {
            for (int i = 0; i < int(frames); ++i)
                if (r.lof.scores[i] > r.maxLof) {
                    r.maxLof = r.lof.scores[i];
                    r.lofFrame = i;
                }
        }
    }

    // Fuzzy energy: inputs are mean level mapped to [0,1] (-60..0 dB) and
    // mean ZCR mapped to [0,1] (0..0.25, i.e. ~6 kHz at 48 kHz). Rules:
    // quiet/dark -> low, loud/bright -> high, mixed -> mid.
    {
        double level01 = clamp01((meanDb + 60.0) / 60.0);
        double bright01 = clamp01(meanZcr / 0.25);
        std::vector<FuzzyRule22> rules;
        auto rule = [](double lc, double bc, double out) {
            FuzzyRule22 fr;
            fr.centres = {lc, bc};
            fr.widths = {0.6, 0.6};
            fr.consequentCentre = out;
            fr.consequentWidth = 0.35;
            fr.sugenoValue = out;
            return fr;
        };
        rules.push_back(rule(0.0, 0.0, 0.1));
        rules.push_back(rule(0.5, 0.5, 0.5));
        rules.push_back(rule(1.0, 1.0, 0.95));
        rules.push_back(rule(1.0, 0.0, 0.7));
        rules.push_back(rule(0.0, 1.0, 0.35));
        r.fuzzy = fuzzyInfer22(rules, {level01, bright01}, 0.0, 1.0);
        r.fuzzyEnergy01 = r.fuzzy.valid && std::isfinite(r.fuzzy.mamdani)
                              ? clamp01(r.fuzzy.mamdani) : 0.0;
    }

    // Apriori over discretised frame tokens: 0 loud, 1 bright, 2 cresty
    // (above the analysed mean). Preview co-occurrence only.
    if (frames >= 8) {
        std::vector<Transaction22> txns;
        for (std::size_t i = 0; i < frames; ++i) {
            Transaction22 t;
            if (r.frameDb[i] > meanDb) t.push_back(0);
            if (r.frameZcr[i] > meanZcr) t.push_back(1);
            if (r.frameCrest[i] > meanCrest) t.push_back(2);
            txns.push_back(t);
        }
        r.rules = associationRules22(txns, 0.15, 0.5);
    }

    // DE preview search: (level offset dB in [-6,6], smoothing in [0,1])
    // minimising smoothed level variance + offset penalty. Suggestion only.
    if (frames >= 4) {
        std::vector<double> db = r.frameDb;
        auto objective = [db](const Vec22& x) {
            double offset = x[0], smooth = x[1];
            double prev = db[0] + offset, var = 0, mean = 0;
            std::vector<double> sm(db.size());
            for (std::size_t i = 0; i < db.size(); ++i) {
                double cur = db[i] + offset;
                prev = smooth * prev + (1 - smooth) * cur;
                sm[i] = prev;
                mean += prev;
            }
            mean /= double(db.size());
            for (double v : sm) var += (v - mean) * (v - mean);
            var /= double(db.size());
            return var + 0.05 * offset * offset;
        };
        Box22 box{{-6.0, 0.0}, {6.0, 1.0}};
        r.meta = diffEvolution22(objective, box, 24, 60, 22);
    }

    // RS + SECDED round-trips of quantised frame levels / flag nibbles.
    {
        Bytes22 levels;
        for (double db : r.frameDb) {
            double q = std::min(255.0, std::max(0.0, (db + 90.0) / 90.0 * 255.0));
            levels.push_back(std::uint8_t(std::lround(q)));
        }
        // Cap the protected block so k+nsym <= 255.
        if (levels.size() > 200) levels.resize(200);
        r.rsParityBytes = 16;
        Bytes22 code = rsEncode22(levels, r.rsParityBytes);
        RsDecode22 dec = rsDecode22(code, r.rsParityBytes);
        r.rsRoundTripOk = dec.ok && dec.data == levels;
        bool ok = true;
        for (std::size_t i = 0; i < frames; ++i) {
            int nibble = (r.frameDb[i] > meanDb ? 1 : 0) |
                         (r.frameZcr[i] > meanZcr ? 2 : 0) |
                         (r.frameCrest[i] > meanCrest ? 4 : 0) |
                         (r.peak >= 0.999 ? 8 : 0);
            HammingDecode22 hd = hammingDecode22(hammingEncode22(nibble));
            if (hd.status != HammingStatus22::Clean || hd.data != nibble) ok = false;
        }
        r.hammingRoundTripOk = ok;
    }

    // Ranked preview-only intents.
    bool silent = r.rms < 1e-4;
    if (silent || frames < 8) {
        r.intents.push_back({"hold-safe", 0.95,
                             silent ? "near-silence: hold current look"
                                    : "too few frames for depth analysis", true});
    }
    if (r.peak >= 0.999)
        r.intents.push_back({"clipping-risk", 0.9,
                             "peak at full scale in analysed window", true});
    if (r.maxIsolation > 0.62 && r.anomalyFrame >= 0)
        r.intents.push_back({"isolation-anomaly", clamp01(r.maxIsolation),
                             "frame " + std::to_string(r.anomalyFrame) +
                                 " isolates unusually fast", true});
    if (r.maxLof > 2.0 && r.lofFrame >= 0)
        r.intents.push_back({"lof-outlier", clamp01(0.5 + 0.1 * r.maxLof),
                             "frame " + std::to_string(r.lofFrame) +
                                 " is a local density outlier", true});
    if (r.fuzzyEnergy01 > 0.7)
        r.intents.push_back({"fuzzy-high-energy", r.fuzzyEnergy01,
                             "fuzzy level/brightness inference reads high energy", true});
    if (!r.rules.empty() && r.rules[0].lift > 1.2)
        r.intents.push_back({"rule-found", clamp01(r.rules[0].confidence),
                             "frame tokens co-occur above chance (lift " +
                                 std::to_string(r.rules[0].lift) + ")", true});
    if (r.hullArea > 6.0)
        r.intents.push_back({"hull-wide", 0.6,
                             "level/brightness cloud spans a wide hull", true});
    if (r.meta.valid)
        r.intents.push_back({"meta-optimised-preview", 0.55,
                             "DE level/smoothing suggestion ready for preview", true});
    if (r.intents.empty())
        r.intents.push_back({"stationary-ok", 0.7,
                             "no anomaly/rule/energy trigger in window", true});
    std::stable_sort(r.intents.begin(), r.intents.end(),
                     [](const DirectorIntent22& a, const DirectorIntent22& b) {
                         bool ah = a.kind == "hold-safe", bh = b.kind == "hold-safe";
                         if (ah != bh) return ah;
                         return a.confidence01 > b.confidence01;
                     });

    std::ostringstream os;
    os << "{\"valid\":true,\"sampleRate\":" << sampleRate_
       << ",\"samples\":" << r.samples << ",\"frames\":" << frames
       << ",\"rms\":" << r.rms << ",\"peak\":" << r.peak
       << ",\"hullArea\":" << r.hullArea
       << ",\"mecRadius\":" << r.mec.radius
       << ",\"maxIsolation\":" << r.maxIsolation
       << ",\"anomalyFrame\":" << r.anomalyFrame
       << ",\"maxLof\":" << r.maxLof << ",\"lofFrame\":" << r.lofFrame
       << ",\"fuzzyEnergy01\":" << r.fuzzyEnergy01
       << ",\"rules\":" << r.rules.size()
       << ",\"meta\":" << metaJson22(r.meta)
       << ",\"rsRoundTripOk\":" << (r.rsRoundTripOk ? "true" : "false")
       << ",\"hammingRoundTripOk\":" << (r.hammingRoundTripOk ? "true" : "false")
       << ",\"previewOnly\":true}";
    r.diagnosticsJson = os.str();
    return r;
}

std::string Session22::explain(const Session22Report& r) const {
    std::ostringstream os;
    if (!r.valid) return "Session22: no usable input; hold-safe preview only.";
    os << "Session22 preview over " << r.frameDb.size() << " frames: rms "
       << r.rms << ", peak " << r.peak << ", hull area " << r.hullArea
       << ", max isolation " << r.maxIsolation << " (frame "
       << r.anomalyFrame << "), max LOF " << r.maxLof << ", fuzzy energy "
       << r.fuzzyEnergy01 << ", " << r.rules.size()
       << " association rules. Models fit on the analysed frames only; "
       << "intents are preview suggestions, nothing was captured or output.";
    return os.str();
}

}  // namespace lumen::audio22
