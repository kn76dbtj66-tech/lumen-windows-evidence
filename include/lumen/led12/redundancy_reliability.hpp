#pragma once
// LUMEN led12 -- redundancy & reliability planning (demo only).
// Models: steady-state availability MTBF/(MTBF+MTTR), series/parallel
// and k-out-of-n reliability (binomial, identical units), exponential
// failure probability over a show, imperfect-coverage failover
// (backup only helps when the fault is detected and switched), frame
// loss during switchover, and Poisson spare provisioning to a service
// level with expected shortage. Planning/preview only: no processor,
// card or path is switched, polled or transmitted to.
#include "lumen/led12/common.hpp"

namespace lumen::led12 {

double availability(double mtbfHours, double mttrHours);  // 0 if invalid
double downtimeHoursPerYear(double availability01,
                            double hoursPerYear = 8760.0);
// Reliability composition; nullopt if any input outside [0,1] or empty.
std::optional<double> seriesReliability(const std::vector<double>& r01);
std::optional<double> parallelReliability(const std::vector<double>& r01);
// P(at least k of n identical units work), each with reliability r01.
std::optional<double> kOutOfN(int k, int n, double r01);
// Primary + backup where failover succeeds with probability coverage01:
// R = rP + (1-rP) * coverage * rB. Coverage 0 => primary alone.
std::optional<double> coveredReliability(double primary01, double backup01,
                                         double coverage01);

double expectedFailures(double hours, double mtbfHours);       // hours/MTBF
double probFailureWithin(double hours, double mtbfHours);      // 1-exp(-t/MTBF)
// Exact inverse: hours at which failure probability reaches p01.
std::optional<double> hoursForFailureProb(double p01, double mtbfHours);

struct FailoverSpec {
    double detectMs = 40.0;      // fault detection time
    double switchMs = 60.0;      // switchover time
    double frameRateHz = 60.0;
    int maxLostFrames = 6;       // show budget
};
struct FailoverPlan {
    bool ok = false;
    double totalMs = 0.0;
    double framePeriodMs = 0.0;
    int lostFrames = 0;          // ceil(total / frame period)
    bool withinBudget = false;
    IssueList issues;
};
FailoverPlan planFailover(const FailoverSpec& spec);
// Largest detect+switch budget (ms) that loses at most maxLostFrames.
std::optional<double> maxFailoverMs(int maxLostFrames, double frameRateHz);

// Poisson spares: demand mean lambda over the service interval.
double poissonCdf(int k, double lambda);  // P(demand <= k), 0 if invalid
// Smallest spare count whose service level P(demand<=k) >= level01.
std::optional<int> minSpares(double lambda, double serviceLevel01);
// E[max(demand-k,0)]: expected units short with k spares on the shelf.
double expectedShortage(int spares, double lambda);

struct RedundancySpec {
    double primaryMtbfHours = 20000.0;
    double primaryMttrHours = 4.0;
    double backupMtbfHours = 20000.0;
    double backupMttrHours = 4.0;
    double coverage01 = 0.95;    // detect+switch success probability
    double showHours = 3.0;
    double spareDemandLambda = 1.2;  // expected failures per interval
    double serviceLevel01 = 0.95;
};
struct RedundancyPlan {
    bool ok = false;
    double singleAvailability01 = 0.0;
    double redundantAvailability01 = 0.0;  // covered, availability domain
    double singleDowntimeHPerYear = 0.0;
    double redundantDowntimeHPerYear = 0.0;
    double showFailureProbSingle01 = 0.0;
    double showFailureProbRedundant01 = 0.0;  // uncovered-failure model
    int spares = 0;
    double spareServiceLevel01 = 0.0;  // achieved P(demand<=spares)
    double expectedShortageUnits = 0.0;
    IssueList issues;
};
RedundancyPlan planRedundancy(const RedundancySpec& spec);

std::string redundancyCsv(const RedundancySpec& spec,
                          const RedundancyPlan& plan);
std::string redundancyJson(const RedundancyPlan& plan,
                           const FailoverPlan& failover);
std::string redundancyReportText(const RedundancyPlan& plan,
                                 const FailoverPlan& failover);
std::string explainRedundancyAI(const RedundancyPlan& plan,
                                const FailoverPlan& failover);

}  // namespace lumen::led12
