#pragma once
// Online (streaming) preference learning: one validated SGD step per
// feedback example, so taste adapts during a show without a batch
// retrain. Prequential evaluation (predict first, then learn) gives an
// honest running accuracy; a Page-Hinkley test on the error stream
// flags taste drift. Snapshots make every adaptation undoable.
#include <cstdint>
#include <deque>
#include <optional>
#include <string>

#include "lumen/teach2/common.hpp"

namespace lumen::teach2 {

struct OnlineConfig {
    double initialLr = 0.35;
    double lrDecay = 0.002;       // lr_t = initialLr / (1 + decay * t)
    double minLr = 0.01;
    double pullToPrior = 0.01;    // L2 pull toward the prior adapter
    double gradClip = 4.0;        // max gradient norm per step
    double maxWeightNorm = 8.0;   // projection ball (excl. temperature)
    double driftDelta = 0.02;     // Page-Hinkley slack
    double driftLambda = 3.0;     // Page-Hinkley alarm threshold
    std::size_t rollingWindow = 50;
    bool valid(std::string* error = nullptr) const;
};

struct UpdateReport {
    bool applied = false;
    std::string error;            // set when rejected / frozen
    double lossBefore = 0.0;      // prequential loss of this example
    double probBefore = 0.5;      // P(observed outcome) before the update
    bool correctBefore = false;   // argmax matched the observed outcome
    double lrUsed = 0.0;
    double gradNorm = 0.0;        // after clipping
    bool clipped = false;
    bool driftAlarm = false;      // taste drift detected on this step
};

struct OnlineStats {
    std::uint64_t updates = 0;
    std::uint64_t correct = 0;    // prequential
    double meanLoss = 0.0;
    double accuracy = 0.0;        // prequential, all time
    double rollingAccuracy = 0.0; // last rollingWindow examples
    std::uint64_t driftAlarms = 0;
    double weightNorm = 0.0;
    double distanceFromPrior = 0.0;
    std::string toJson() const;
};

class OnlineLearner {
public:
    explicit OnlineLearner(AdapterWeights prior, OnlineConfig config = {});

    // One example: pairwise (incl. edit-delta), pointwise label, or
    // soft rating. Invalid examples and frozen learners reject cleanly.
    UpdateReport update(const PreferenceExample& ex);
    // Batch convenience; stops at nothing, reports aggregate.
    struct BatchReport {
        std::size_t applied = 0, rejected = 0;
        double meanLossBefore = 0.0;
        bool driftAlarm = false;
    };
    BatchReport updateBatch(const std::vector<PreferenceExample>& examples);

    const AdapterWeights& weights() const { return w_; }
    const AdapterWeights& prior() const { return prior_; }
    double probability(const SceneFeatures& s, const ShowContext& c) const {
        return w_.probability(s, c);
    }
    double learningRate() const;
    OnlineStats stats() const;
    bool driftDetected() const { return driftLatched_; }
    void clearDrift() { driftLatched_ = false; resetDriftDetector(); }

    void setFrozen(bool frozen) { frozen_ = frozen; }
    bool frozen() const { return frozen_; }
    void resetToPrior();

    // Undoable adaptation: snapshot/restore full learner state.
    struct Snapshot {
        AdapterWeights weights;
        std::uint64_t updates = 0, correct = 0, driftAlarms = 0;
        double lossSum = 0.0;
        std::string toJson() const;
        static std::optional<Snapshot> fromJson(const std::string& json,
                                                std::string* error = nullptr);
    };
    Snapshot snapshot() const;
    bool restore(const Snapshot& snap, std::string* error = nullptr);

private:
    void resetDriftDetector();
    AdapterWeights prior_, w_;
    OnlineConfig cfg_;
    bool frozen_ = false;
    std::uint64_t updates_ = 0, correct_ = 0, driftAlarms_ = 0;
    double lossSum_ = 0.0;
    std::deque<int> rolling_;  // 1 = correct
    // Page-Hinkley state over the 0/1 error stream.
    double phMean_ = 0.0, phCum_ = 0.0, phMin_ = 0.0;
    std::uint64_t phN_ = 0;
    bool driftLatched_ = false;
};

}  // namespace lumen::teach2
