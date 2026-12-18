// LUMEN audio22 — interpretable-rule & density-anomaly previews: fuzzy
// membership/inference (Mamdani + Sugeno), Apriori association-rule mining,
// isolation forest and local outlier factor (LOF). Earlier layers had
// probabilistic/black-box models (audio18-21) and VAE reconstruction
// anomaly (audio21); no fuzzy system, association mining or isolation/LOF
// anomaly score existed before. Scores/rules are preview explanations for
// a human operator. No capture, no output.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "lumen/audio22/meta22.hpp"  // Vec22 / Matrix22

namespace lumen::audio22 {

// ---- Fuzzy membership ---------------------------------------------------------
double fuzzyTri22(double x, double a, double b, double c);       // peak at b
double fuzzyTrap22(double x, double a, double b, double c, double d);
double fuzzyGauss22(double x, double centre, double sigma);
double fuzzySigmoid22(double x, double centre, double slope);    // rising
double fuzzyAnd22(double a, double b);        // min
double fuzzyOr22(double a, double b);         // max
double fuzzyNot22(double a);                  // 1-a
double fuzzyProduct22(double a, double b);    // product t-norm
double fuzzyProbSum22(double a, double b);    // a+b-a*b t-conorm

struct FuzzyRule22 {
    // Antecedent: membership of each input in a triangular set.
    std::vector<double> centres;  // per-input triangle centre
    std::vector<double> widths;   // per-input half-width (>0)
    double consequentCentre = 0.0;   // Mamdani output triangle centre
    double consequentWidth = 1.0;    // Mamdani output half-width (>0)
    double sugenoValue = 0.0;        // Sugeno constant consequent
    double weight = 1.0;
};
struct FuzzyResult22 {
    double mamdani = 0.0;      // centroid-defuzzified output (NaN if no rule fires)
    double sugeno = 0.0;       // firing-strength weighted average
    Vec22 firing;              // per-rule firing strength in [0,1]
    bool valid = false;
};
// Mamdani: min-antecedent, clip consequent triangles, max-aggregate,
// centroid over [outLo,outHi] grid. Sugeno uses the same firing strengths.
FuzzyResult22 fuzzyInfer22(const std::vector<FuzzyRule22>& rules,
                           const Vec22& inputs, double outLo, double outHi,
                           int grid = 401);

// ---- Apriori association rules --------------------------------------------------
using Transaction22 = std::vector<int>;  // item ids, treated as a set
struct Itemset22 {
    std::vector<int> items;  // sorted
    double support = 0.0;    // fraction of transactions
    int count = 0;
};
struct AssocRule22 {
    std::vector<int> antecedent;
    std::vector<int> consequent;
    double support = 0.0;
    double confidence = 0.0;
    double lift = 0.0;
};
// All frequent itemsets with support >= minSupport (level-wise Apriori).
std::vector<Itemset22> apriori22(const std::vector<Transaction22>& txns,
                                 double minSupport);
std::vector<AssocRule22> associationRules22(
    const std::vector<Transaction22>& txns, double minSupport,
    double minConfidence);

// ---- Isolation forest -------------------------------------------------------------
struct Isolation22 {
    Vec22 scores;        // anomaly score in (0,1); >0.5 ~ anomalous
    Vec22 avgPath;       // mean isolation path length
    bool valid = false;
};
// Random axis-aligned isolation trees (seeded); score = 2^(-E[h]/c(n)).
Isolation22 isolationForest22(const Matrix22& x, int trees = 100,
                              int subsample = 256, std::uint64_t seed = 1);
double isolationC22(int n);  // expected path length of unsuccessful BST search

// ---- Local outlier factor -----------------------------------------------------------
struct Lof22 {
    Vec22 scores;  // ~1 inlier, >>1 outlier
    bool valid = false;
};
Lof22 localOutlierFactor22(const Matrix22& x, int k = 5);

std::string ruleJson22(const FuzzyResult22& f, const Isolation22& iso);
std::string ruleExplain22();

}  // namespace lumen::audio22
