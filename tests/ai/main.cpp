// Tests for the trained Neural Director C++ inference (src/ai/).
// Parity: predictions on ai/models/fixtures.json must match the NumPy
// reference outputs within 1e-4. Run from repo root:
//   g++ -std=c++20 -I include tests/ai/main.cpp src/ai/neural_director.cpp -o /tmp/ai_tests
//   /tmp/ai_tests ai/models/neural_director_v1.json ai/models/fixtures.json
#include "lumen/ai/neural_director.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {
// Extract every number inside the array following `"key":` up to its closing
// bracket at the same nesting depth (fixtures are machine-generated).
std::vector<double> numbersAfter(const std::string& s, const std::string& key,
                                 std::size_t& pos) {
    pos = s.find(key, pos);
    std::vector<double> out;
    if (pos == std::string::npos) return out;
    pos = s.find('[', pos);
    int depth = 0;
    std::size_t i = pos;
    for (; i < s.size(); ++i) {
        if (s[i] == '[') ++depth;
        else if (s[i] == ']' && --depth == 0) break;
        else if ((s[i] == '-' || (s[i] >= '0' && s[i] <= '9')) &&
                 (i == 0 || s[i - 1] == '[' || s[i - 1] == ',' || s[i - 1] == ' ')) {
            char* end = nullptr;
            out.push_back(std::strtod(s.c_str() + i, &end));
            i = static_cast<std::size_t>(end - s.c_str()) - 1;
        }
    }
    pos = i;
    return out;
}
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}
}  // namespace

int main(int argc, char** argv) {
    const std::string modelPath = argc > 1 ? argv[1] : "ai/models/neural_director_v1.json";
    const std::string fixturesPath = argc > 2 ? argv[2] : "ai/models/fixtures.json";

    lumen::ai::NeuralDirectorModel model;
    std::string error;
    check(model.loadFromJsonFile(modelPath, &error), "model loads from JSON weights");
    if (!model.loaded()) { std::printf("error: %s\n", error.c_str()); return 1; }

    std::ifstream in(fixturesPath);
    std::stringstream ss; ss << in.rdbuf();
    const std::string fixtures = ss.str();
    check(!fixtures.empty(), "fixtures file readable");

    std::size_t pos = 0;
    int nFixtures = 0;
    double maxRegErr = 0, maxLogitErr = 0;
    while (true) {
        std::size_t save = pos;
        auto input = numbersAfter(fixtures, "\"input\"", pos);
        if (input.empty()) { pos = save; break; }
        auto reg = numbersAfter(fixtures, "\"reg\"", pos);
        auto logits = numbersAfter(fixtures, "\"logits\"", pos);
        check(static_cast<int>(input.size()) == lumen::ai::kDirectorInputDim,
              "fixture input dim = 203");
        auto pred = model.predict(input);
        for (int i = 0; i < 9; ++i)
            maxRegErr = std::max(maxRegErr, std::abs(pred.rawReg[i] - reg[i]));
        std::size_t k = 0;
        for (auto& head : pred.logits)
            for (double v : head) maxLogitErr = std::max(maxLogitErr, std::abs(v - logits[k++]));
        check(pred.intensity >= 0 && pred.intensity <= 1 && pred.hue >= 0 && pred.hue < 1 &&
              pred.strobeLevel >= 0 && pred.strobeLevel <= 1 &&
              pred.sectionConfidence > 0 && pred.sectionConfidence <= 1,
              "prediction ranges sane");
        ++nFixtures;
    }
    std::printf("fixtures=%d maxRegErr=%.2e maxLogitErr=%.2e\n", nFixtures, maxRegErr, maxLogitErr);
    check(nFixtures >= 6, "at least 6 parity fixtures");
    check(maxRegErr < 1e-4, "C++ regression matches NumPy within 1e-4");
    check(maxLogitErr < 1e-4, "C++ logits match NumPy within 1e-4");

    // F1: oversize sparse model file rejected by stat cap, named error;
    // the valid model above already round-tripped through the loader.
    {
        namespace fs = std::filesystem;
        const std::string big =
            (fs::temp_directory_path() / "lumen_neural_model_big.json").string();
        { std::ofstream f(big, std::ios::binary); }
        fs::resize_file(big, lumen::ai::kMaxModelFileBytes + 1);
        lumen::ai::NeuralDirectorModel bigModel;
        std::string bigError;
        check(!bigModel.loadFromJsonFile(big, &bigError),
              "oversize model file rejected");
        check(bigError.find("file too large") != std::string::npos &&
                  bigError.find("kMaxModelFileBytes") != std::string::npos,
              "model cap error named");
        check(!bigModel.loaded(), "oversize model not loaded");
        fs::remove(big);
    }

    bool threw = false;
    try { model.predict({1, 2, 3}); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "wrong input size throws");

    std::printf(failures ? "FAILURES: %d\n" : "ALL PASS\n", failures);
    return failures ? 1 : 0;
}
