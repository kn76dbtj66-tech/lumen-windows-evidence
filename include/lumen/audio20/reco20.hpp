// LUMEN audio20 — recommender systems: explicit-feedback matrix
// factorisation by ALS (with user/item biases), BPR implicit-feedback
// factorisation, item-item cosine collaborative filtering, shrunk
// popularity baseline, and ranking metrics (precision/recall/NDCG/MAP/
// hit-rate/coverage/novelty). Distinct from audio14 NMF (non-negative,
// spectrogram parts) and audio15 clustering. Preview-only suggestions.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace lumen::audio20 {

struct Rating20 {
    int user = 0, item = 0;
    double rating = 0.0;
};

// r_hat = mu + b_u + b_i + p_u . q_i, fitted by alternating least squares.
struct MatrixFactorization20 {
    bool valid = false;
    int users = 0, items = 0, factors = 0;
    double mu = 0.0;
    std::vector<double> userBias, itemBias;
    std::vector<std::vector<double>> P, Q;  // users x k, items x k
    std::vector<double> trainRmseHistory;   // per ALS sweep
    double predict(int user, int item) const;  // cold user/item -> mu+biases known
    // Top-N unseen items for a user, best first.
    std::vector<int> recommend(int user, int n,
                               const std::unordered_set<int>& seen) const;
    double rmse(const std::vector<Rating20>& ratings) const;
    double mae(const std::vector<Rating20>& ratings) const;
};
MatrixFactorization20 trainAls20(const std::vector<Rating20>& ratings,
                                 int users, int items, int factors = 8,
                                 double lambda = 0.1, int iterations = 20,
                                 std::uint32_t seed = 1);

// Bayesian Personalized Ranking: maximise log sigmoid(p_u.(q_pos - q_neg))
// by SGD over observed positives with uniformly sampled negatives.
struct Bpr20 {
    bool valid = false;
    int users = 0, items = 0, factors = 0;
    std::vector<std::vector<double>> P, Q;
    std::vector<double> itemBias;
    double trainAuc = 0.0;  // pairwise AUC on observed vs sampled negatives
    double score(int user, int item) const;
    std::vector<int> recommend(int user, int n,
                               const std::unordered_set<int>& seen) const;
};
Bpr20 trainBpr20(const std::vector<Rating20>& positives, int users, int items,
                 int factors = 8, double lr = 0.05, double lambda = 1e-4,
                 int epochs = 50, std::uint32_t seed = 1);

// Item-item CF: mean-centred cosine similarity between items over
// co-rating users; prediction is the similarity-weighted deviation sum.
struct ItemItemCf20 {
    bool valid = false;
    int users = 0, items = 0;
    std::vector<double> userMean, itemMean;
    std::vector<std::vector<double>> sim;      // items x items
    std::vector<std::vector<double>> byUser;   // users x items, NaN = unrated
    double predict(int user, int item) const;
    std::vector<int> recommend(int user, int n) const;  // excludes rated
    std::vector<int> similarItems(int item, int n) const;
};
ItemItemCf20 trainItemItem20(const std::vector<Rating20>& ratings,
                             int users, int items);

// Shrunk popularity: (sum + m*mu) / (count + m).
struct Popularity20 {
    bool valid = false;
    double mu = 0.0;
    std::vector<double> score;  // per item
    std::vector<int> count;
    std::vector<int> recommend(int n, const std::unordered_set<int>& seen) const;
};
Popularity20 trainPopularity20(const std::vector<Rating20>& ratings, int items,
                               double shrink = 10.0);

// ---- Ranking metrics (ranked list vs relevant set / graded gains) --------
double precisionAtK20(const std::vector<int>& ranked,
                      const std::unordered_set<int>& relevant, int k);
double recallAtK20(const std::vector<int>& ranked,
                   const std::unordered_set<int>& relevant, int k);
double hitRateAtK20(const std::vector<int>& ranked,
                    const std::unordered_set<int>& relevant, int k);
// Graded NDCG: gains[item] (missing = 0), discount 1/log2(rank+1).
double ndcgAtK20(const std::vector<int>& ranked,
                 const std::vector<double>& gains, int k);
double averagePrecision20(const std::vector<int>& ranked,
                          const std::unordered_set<int>& relevant);
// Fraction of the catalogue appearing in any recommendation list.
double catalogueCoverage20(const std::vector<std::vector<int>>& lists, int items);
// Mean self-information -log2(popularity fraction) of recommended items.
double novelty20(const std::vector<int>& ranked,
                 const std::vector<double>& itemPopularity01);

std::string mfJson20(const MatrixFactorization20& m);
std::string mfExplain20(const MatrixFactorization20& m);
std::string bprJson20(const Bpr20& b);
std::string bprExplain20(const Bpr20& b);

}  // namespace lumen::audio20
