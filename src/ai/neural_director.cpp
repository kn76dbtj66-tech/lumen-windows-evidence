// Neural Director inference: dependency-free MLP forward pass over the JSON
// weights exported by ai/train_director.py. Numerically matches the NumPy
// reference (parity fixtures in ai/models/fixtures.json, tests/ai/main.cpp).
#include "lumen/ai/neural_director.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace lumen::ai {
namespace {

// Minimal JSON value parser (objects, arrays, strings, numbers, literals) —
// enough for our own exported weights; not a general-purpose JSON library.
struct Json {
    enum Type { Null, Num, Str, Arr, Obj } type = Null;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;
    const Json* find(const std::string& key) const {
        for (auto& kv : obj) if (kv.first == key) return &kv.second;
        return nullptr;
    }
};

struct Parser {
    const char* p;
    explicit Parser(const std::string& s) : p(s.data()) {}
    void ws() { while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') ++p; }
    Json value() {
        ws();
        if (*p == '{') {
            Json j; j.type = Json::Obj; ++p; ws();
            if (*p == '}') { ++p; return j; }
            while (true) {
                Json k = value(); ws(); ++p;  // ':'
                j.obj.emplace_back(k.str, value()); ws();
                if (*p == ',') { ++p; continue; }
                ++p; break;  // '}'
            }
            return j;
        }
        if (*p == '[') {
            Json j; j.type = Json::Arr; ++p; ws();
            if (*p == ']') { ++p; return j; }
            while (true) {
                j.arr.push_back(value()); ws();
                if (*p == ',') { ++p; continue; }
                ++p; break;  // ']'
            }
            return j;
        }
        if (*p == '"') {
            Json j; j.type = Json::Str; ++p;
            while (*p != '"') { if (*p == '\\') ++p; j.str += *p++; }
            ++p; return j;
        }
        char* end = nullptr;
        Json j; j.type = Json::Num; j.num = std::strtod(p, &end); p = end;
        return j;
    }
};

std::vector<double> toVec(const Json& j) {
    std::vector<double> v; v.reserve(j.arr.size());
    for (auto& e : j.arr) v.push_back(e.num);
    return v;
}
std::vector<std::vector<double>> toMat(const Json& j) {
    std::vector<std::vector<double>> m; m.reserve(j.arr.size());
    for (auto& row : j.arr) m.push_back(toVec(row));
    return m;
}

std::vector<double> denseRelu(const std::vector<double>& x,
                              const std::vector<std::vector<double>>& W,
                              const std::vector<double>& b) {
    std::vector<double> out = b;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (x[i] != 0.0)
            for (std::size_t j = 0; j < out.size(); ++j) out[j] += x[i] * W[i][j];
    for (auto& v : out) v = std::max(0.0, v);
    return out;
}
std::vector<double> dense(const std::vector<double>& x,
                          const std::vector<std::vector<double>>& W,
                          const std::vector<double>& b) {
    std::vector<double> out = b;
    for (std::size_t i = 0; i < x.size(); ++i)
        for (std::size_t j = 0; j < out.size(); ++j) out[j] += x[i] * W[i][j];
    return out;
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

}  // namespace

const std::array<const char*, 8>& NeuralDirectorModel::sectionLabels() {
    static const std::array<const char*, 8> v = {"intro", "verse", "build", "chorus",
                                                 "drop", "breakdown", "bridge", "outro"};
    return v;
}
const std::array<const char*, 5>& NeuralDirectorModel::movementLabels() {
    static const std::array<const char*, 5> v = {"static", "slow_sweep", "beat_pulse",
                                                 "fast_chase", "strobe_burst"};
    return v;
}
const std::array<const char*, 5>& NeuralDirectorModel::spatialLabels() {
    static const std::array<const char*, 5> v = {"full_stage", "center_focus", "symmetric",
                                                 "alternating", "zones"};
    return v;
}
const std::array<const char*, 3>& NeuralDirectorModel::transitionLabels() {
    static const std::array<const char*, 3> v = {"fade", "snap", "beat_sync"};
    return v;
}

bool NeuralDirectorModel::loadFromJsonFile(const std::string& path, std::string* error) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);  // stat first (F1)
    if (ec) { if (error) *error = "cannot open " + path; return false; }
    if (size > kMaxModelFileBytes) {
        if (error) *error =
            "file too large: " + path + " is " + std::to_string(size) +
                    " bytes, cap is " + std::to_string(kMaxModelFileBytes) +
                    " bytes (kMaxModelFileBytes)";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) { if (error) *error = "cannot open " + path; return false; }
    std::string text(static_cast<std::size_t>(size), '\0');
    if (size > 0) in.read(text.data(), static_cast<std::streamsize>(size));
    if (static_cast<std::uintmax_t>(in.gcount()) != size || in.peek() != EOF) {
        if (error) *error = "cannot read " + path;  // truncated or grew
        return false;
    }
    return loadFromJsonString(text, error);
}

bool NeuralDirectorModel::loadFromJsonString(const std::string& json, std::string* error) {
    Json root = Parser(json).value();
    auto need = [&](const char* key) -> const Json* {
        const Json* j = root.find(key);
        if (!j && error) *error = std::string("missing key ") + key;
        return j;
    };
    const Json *mean = need("input_mean"), *stdv = need("input_std"),
               *W1 = need("W1"), *b1 = need("b1"), *W2 = need("W2"), *b2 = need("b2"),
               *Wr = need("Wr"), *br = need("br"), *Wc = need("Wc"), *bc = need("bc");
    if (!mean || !stdv || !W1 || !b1 || !W2 || !b2 || !Wr || !br || !Wc || !bc)
        return false;
    mean_ = toVec(*mean); std_ = toVec(*stdv);
    W1_ = toMat(*W1); b1_ = toVec(*b1);
    W2_ = toMat(*W2); b2_ = toVec(*b2);
    Wr_ = toMat(*Wr); br_ = toVec(*br);
    Wc_.clear(); bc_.clear();
    for (auto& head : Wc->arr) Wc_.push_back(toMat(head));
    for (auto& head : bc->arr) bc_.push_back(toVec(head));
    h1_ = static_cast<int>(b1_.size()); h2_ = static_cast<int>(b2_.size());
    if (static_cast<int>(mean_.size()) != kDirectorInputDim || Wc_.size() != 4) {
        if (error) *error = "unexpected model dimensions";
        return false;
    }
    loaded_ = true;
    return true;
}

DirectorPrediction NeuralDirectorModel::predict(const std::vector<double>& input) const {
    if (!loaded_) throw std::logic_error("NeuralDirectorModel not loaded");
    if (static_cast<int>(input.size()) != kDirectorInputDim)
        throw std::invalid_argument("input must have 203 features");
    std::vector<double> x(kDirectorInputDim);
    for (int i = 0; i < kDirectorInputDim; ++i) x[i] = (input[i] - mean_[i]) / std_[i];
    auto h1 = denseRelu(x, W1_, b1_);
    auto h2 = denseRelu(h1, W2_, b2_);
    auto reg = dense(h2, Wr_, br_);

    DirectorPrediction out;
    for (int i = 0; i < 9; ++i) out.rawReg[i] = reg[i];
    double hue = std::atan2(reg[0], reg[1]) / 6.283185307179586;  // 2*pi
    out.hue = hue < 0 ? hue + 1 : hue;
    out.contrast = clamp01(reg[2]);  out.intensity = clamp01(reg[3]);
    out.amplitude = clamp01(reg[4]); out.speed = clamp01(reg[5]);
    out.spread = clamp01(reg[6]);    out.strobeLevel = clamp01(reg[7]);
    out.transitionTime = clamp01(reg[8]);

    int* heads[4] = {&out.section, &out.movement, &out.spatial, &out.transition};
    for (int k = 0; k < 4; ++k) {
        auto logits = dense(h2, Wc_[k], bc_[k]);
        *heads[k] = static_cast<int>(
            std::max_element(logits.begin(), logits.end()) - logits.begin());
        if (k == 0) {
            double mx = *std::max_element(logits.begin(), logits.end()), sum = 0;
            for (double l : logits) sum += std::exp(l - mx);
            out.sectionConfidence = std::exp(logits[out.section] - mx) / sum;
        }
        out.logits.push_back(std::move(logits));
    }
    return out;
}

}  // namespace lumen::ai
