#pragma once
// LUMEN converse depth-3: local LM abstraction (converse3 slice).
//
// Depth over converse (dialogue) + converse2 (extraction/routing/handoff)
// + copilot (hybrid RAG, NullLm/LlamaCppLm stubs) + perfprofile (AiTier):
//
//  1. QUANTIZED MODEL TIERS. A planning catalogue of local model classes
//     (0.5B..7B) x quantization formats (Q2_K..F16) with weight/KV-cache
//     RAM estimates, descriptor validation (pinned SHA-256, licence,
//     size-vs-estimate sanity) and tier plans (context, RAG depth,
//     reply cap, threads, timeout, sampling). Selection is conservative:
//     perfprofile's hardware/power/thermal ceiling first, then the
//     largest *verified, already-on-disk* descriptor that fits; no
//     verified model => rules/extractive, which is always complete.
//     Nothing here downloads, phones home, or touches the network.
//  2. BACKEND ABSTRACTION. ILmBackend (load/unload/health/generate with
//     cancellation, timeout and finish reasons, never throws across the
//     boundary), a deterministic MockLmBackend for tests/demo, an
//     adapter for the legacy copilot::LocalLm, and a llama.cpp backend
//     shell that reports unavailable until actually linked
//     (LUMEN_WITH_LLAMACPP) AND given a checksum-verified GGUF file
//     (file/hash probes are injected; this slice does no file I/O).
//  3. GROUNDED RAG PIPELINE. converse2 query expansion -> copilot hybrid
//     retrieval -> dedupe/diversify -> token-budget trimming with
//     contiguous citation renumbering -> extractive answer built from
//     the same evidence -> optional LM *rephrase only*, validated
//     (citations exist, no invented numbers, no physical-output
//     vocabulary, length cap). Any LM failure/timeout/cancel/invalid
//     output falls back to the extractive answer, flagged degraded.
//     Abstention never calls the LM (no evidence, no generation).
//     Safety-refusal routes short-circuit before retrieval. Bounded
//     LRU answer cache with TTL. The LM never emits intents.
//  4. LOW-POWER DEGRADE. Pure power/thermal/CPU/RAM/live-show policy
//     mapping to Full/Reduced/Minimal/RulesOnly/Emergency plans
//     (smaller tier, context, RAG depth, reply, threads; streaming
//     off), a hysteresis governor (downgrade immediately, upgrade only
//     after sustained headroom + cooldown, so it cannot flap mid-show)
//     and a throughput monitor that steps down on slow/timeout streaks.
//
// Demo mode only: no physical-output intent or vocabulary is produced;
// requests for one are refused, LM text proposing one is rejected.
#include "lumen/converse2/converse2.hpp"
#include "lumen/perfprofile/ai_tier.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::converse3 {

using perfprofile::AiTier;
using perfprofile::HardwareInfo;
using perfprofile::PowerMode;

// ======================= quantization & tiers =======================
enum class QuantFormat { None, Q2_K, Q3_K_M, Q4_K_M, Q5_K_M, Q8_0, F16 };
const char* toString(QuantFormat q);
std::optional<QuantFormat> quantFromString(const std::string& s);
// Effective bits/weight incl. scale overhead (planning figures).
double bitsPerWeight(QuantFormat q);
// Resident estimates (MB, decimal). KV estimate assumes 8-bit KV cache
// and a typical GQA layout for the parameter class; both are planning
// budgets, not claims about a specific checkpoint.
double estimateWeightsMb(double paramsB, QuantFormat q);
double estimateKvCacheMb(double paramsB, std::size_t contextTokens);
double estimateResidentMb(double paramsB, QuantFormat q,
                          std::size_t contextTokens);  // +15% runtime

struct ModelDescriptor {
    std::string id;            // stable local id, e.g. "tiny-0.5b-q4"
    std::string name;
    double paramsB = 0.0;
    QuantFormat quant = QuantFormat::Q4_K_M;
    std::size_t contextTokens = 4096;
    double fileSizeMb = 0.0;   // 0 = unknown (template)
    std::string sha256;        // pinned, 64 hex; empty = unverifiable
    std::string license;
    std::string localPath;     // operator-placed file; never fetched
    bool verified = false;     // checksum checked by the operator/backend
    bool instructionTuned = true;
    std::vector<std::string> languages;  // "it","en",...
};
// Hard errors: no id/params, unpinned or malformed SHA-256, no licence,
// file size wildly off the quantized estimate (>35%), context < 512.
// Warnings: not yet verified, no local path, not instruction tuned.
copilot::Validation validateDescriptor(const ModelDescriptor& d);
// Indicative model *classes* per tier (no URL/path/hash: not downloads).
std::vector<ModelDescriptor> catalogTemplates();

struct TierPlan {
    AiTier tier = AiTier::RulesOnly;
    QuantFormat quant = QuantFormat::None;
    double paramsB = 0.0;
    std::size_t contextTokens = 0;    // 0 = no LM
    std::size_t ragChunks = 5;
    std::size_t evidenceTokens = 0;   // prompt evidence budget
    std::size_t maxReplyTokens = 0;
    int threads = 1;                  // cap: leave cores for the show
    double timeoutMs = 0;             // generation deadline (0 = no LM)
    double temperature = 0.2;
    double topP = 0.9;
    double repeatPenalty = 1.1;
    double ramBudgetMb = 16;
    double minTokensPerSec = 0;       // below: throughput degrade
    bool lmAllowed = false;
    bool streamingAllowed = false;
};
TierPlan planForTier(AiTier tier, int logicalCores = 4);
// Highest-quality quantization whose resident estimate fits the budget
// (None when even Q2_K does not fit).
QuantFormat chooseQuant(double paramsB, double ramBudgetMb,
                        std::size_t contextTokens);
bool descriptorFitsPlan(const ModelDescriptor& d, const TierPlan& plan,
                        double freeRamMb = 0);  // 0 free = unknown, ignore

struct ModelSelection {
    std::optional<ModelDescriptor> model;  // nullopt = rules/extractive
    TierPlan plan;
    AiTier ceiling = AiTier::RulesOnly;    // perfprofile ceiling applied
    bool degraded = false;                 // below ceiling / no model
    std::vector<std::string> reasons;      // audit / explainability
};
// Ceiling from perfprofile (RAM reserve, power, battery, thermal, Pi),
// then largest verified descriptor fitting a tier at/below the ceiling.
ModelSelection selectModel(const std::vector<ModelDescriptor>& available,
                           const HardwareInfo& hw,
                           PowerMode power = PowerMode::Balanced,
                           double thermal01 = 0.0);
std::string serializePlan(const TierPlan& p);  // key=value lines

// ========================== LM backends =============================
enum class FinishReason {
    Stop, MaxTokens, Timeout, Cancelled, Error, Unavailable
};
const char* toString(FinishReason r);

struct GenerationRequest {
    std::string systemPrompt;
    std::string prompt;
    std::size_t maxTokens = 256;
    double temperature = 0.2;
    double topP = 0.9;
    double repeatPenalty = 1.1;
    double timeoutMs = 0;                 // 0 = backend default
    std::uint32_t seed = 0;               // 0 = backend default
    std::vector<std::string> stopSequences;
    // Streaming sink (may be empty). Streamed text is provisional: the
    // pipeline validates the complete text and discards it on failure.
    std::function<void(std::string_view)> onToken;
};
struct GenerationResult {
    std::string text;
    FinishReason finish = FinishReason::Unavailable;
    std::size_t promptTokens = 0;
    std::size_t generatedTokens = 0;
    double latencyMs = 0;
    std::string error;                    // set on Error/Unavailable
    [[nodiscard]] bool ok() const {
        return finish == FinishReason::Stop ||
               finish == FinishReason::MaxTokens;
    }
};
struct BackendHealth {
    bool available = false;
    bool loaded = false;
    std::string detail;
    double lastLatencyMs = 0;
    double emaTokensPerSec = 0;
    int consecutiveFailures = 0;
};
class CancelToken {
public:
    void cancel() { flag_->store(true); }
    [[nodiscard]] bool cancelled() const { return flag_->load(); }
    void reset() { flag_->store(false); }

private:
    std::shared_ptr<std::atomic<bool>> flag_ =
        std::make_shared<std::atomic<bool>>(false);
};

class ILmBackend {
public:
    virtual ~ILmBackend() = default;
    [[nodiscard]] virtual std::string id() const = 0;
    [[nodiscard]] virtual ModelDescriptor descriptor() const = 0;
    [[nodiscard]] virtual bool available() const = 0;
    [[nodiscard]] virtual bool loaded() const = 0;
    virtual bool load() = 0;    // false = stays on extractive path
    virtual void unload() = 0;
    // Never throws; failures come back as finish/error.
    virtual GenerationResult generate(const GenerationRequest& req,
                                      const CancelToken& cancel) = 0;
    [[nodiscard]] virtual BackendHealth health() const = 0;
};

// Deterministic scripted backend: tests, demo, UI previews. Responses
// are consumed in order (last one repeats); every request is recorded.
class MockLmBackend : public ILmBackend {
public:
    explicit MockLmBackend(ModelDescriptor desc = {},
                           std::vector<GenerationResult> script = {});
    void setAvailable(bool a) { available_ = a; }
    void pushResponse(GenerationResult r) { script_.push_back(std::move(r)); }
    void pushText(std::string text, double latencyMs = 10);
    [[nodiscard]] const std::vector<GenerationRequest>& requests() const {
        return requests_;
    }
    [[nodiscard]] int loadCount() const { return loadCount_; }

    [[nodiscard]] std::string id() const override;
    [[nodiscard]] ModelDescriptor descriptor() const override { return desc_; }
    [[nodiscard]] bool available() const override { return available_; }
    [[nodiscard]] bool loaded() const override { return loaded_; }
    bool load() override;
    void unload() override { loaded_ = false; }
    GenerationResult generate(const GenerationRequest& req,
                              const CancelToken& cancel) override;
    [[nodiscard]] BackendHealth health() const override;

private:
    ModelDescriptor desc_;
    std::vector<GenerationResult> script_;
    std::size_t next_ = 0;
    bool available_ = true;
    bool loaded_ = false;
    int loadCount_ = 0;
    std::vector<GenerationRequest> requests_;
    BackendHealth health_;
};

// Rules/extractive placeholder: available as a *path*, never generates.
class UnavailableBackend : public ILmBackend {
public:
    [[nodiscard]] std::string id() const override { return "rules-only"; }
    [[nodiscard]] ModelDescriptor descriptor() const override { return {}; }
    [[nodiscard]] bool available() const override { return false; }
    [[nodiscard]] bool loaded() const override { return false; }
    bool load() override { return false; }
    void unload() override {}
    GenerationResult generate(const GenerationRequest&,
                              const CancelToken&) override;
    [[nodiscard]] BackendHealth health() const override;
};

// Adapter for the legacy copilot::LocalLm (NullLm / LlamaCppLm).
class LegacyLmBackend : public ILmBackend {
public:
    LegacyLmBackend(std::shared_ptr<copilot::LocalLm> lm,
                    ModelDescriptor desc = {});
    [[nodiscard]] std::string id() const override;
    [[nodiscard]] ModelDescriptor descriptor() const override { return desc_; }
    [[nodiscard]] bool available() const override;
    [[nodiscard]] bool loaded() const override { return available(); }
    bool load() override { return available(); }
    void unload() override {}
    GenerationResult generate(const GenerationRequest& req,
                              const CancelToken& cancel) override;
    [[nodiscard]] BackendHealth health() const override;

private:
    std::shared_ptr<copilot::LocalLm> lm_;
    ModelDescriptor desc_;
    BackendHealth health_;
};

// llama.cpp shell. Real inference needs the library linked
// (LUMEN_WITH_LLAMACPP) plus a checksum-verified local GGUF; until then
// available()==false and generate() reports Unavailable. File/hash
// probes are injected so this slice performs no I/O of its own.
class LlamaCppBackend : public ILmBackend {
public:
    using FileProbe = std::function<bool(const std::string& path)>;
    using HashProbe =
        std::function<bool(const std::string& path, const std::string& sha)>;
    LlamaCppBackend(ModelDescriptor desc, FileProbe fileExists = nullptr,
                    HashProbe hashMatches = nullptr);
    static constexpr bool compiledIn() {
#ifdef LUMEN_WITH_LLAMACPP
        return true;
#else
        return false;
#endif
    }
    [[nodiscard]] std::string id() const override;
    [[nodiscard]] ModelDescriptor descriptor() const override { return desc_; }
    [[nodiscard]] bool available() const override;
    [[nodiscard]] bool loaded() const override { return loaded_; }
    bool load() override;
    void unload() override { loaded_ = false; }
    GenerationResult generate(const GenerationRequest& req,
                              const CancelToken& cancel) override;
    [[nodiscard]] BackendHealth health() const override;

private:
    ModelDescriptor desc_;
    FileProbe fileExists_;
    HashProbe hashMatches_;
    bool loaded_ = false;
    BackendHealth health_;
};

// Registry of candidate backends; picks the first available+loadable
// one whose descriptor fits the plan, in registration (preference)
// order, and reports why the others were skipped.
class BackendRegistry {
public:
    void add(std::shared_ptr<ILmBackend> backend);
    struct Pick {
        std::shared_ptr<ILmBackend> backend;  // null = extractive
        std::vector<std::string> skipped;     // "id: reason"
    };
    Pick pick(const TierPlan& plan, double freeRamMb = 0);
    [[nodiscard]] std::size_t size() const { return backends_.size(); }

private:
    std::vector<std::shared_ptr<ILmBackend>> backends_;
};

// ============================ RAG pipeline ==========================
std::size_t estimateTokens(const std::string& text);  // ~4 chars/token

struct Evidence {
    copilot::Chunk chunk;      // text possibly trimmed to budget
    double score = 0;
    int citation = 0;          // 1-based, contiguous after renumbering
    bool trimmed = false;
};
struct Retrieval {
    std::vector<Evidence> evidence;
    bool abstained = true;
    double bestScore = 0;
    std::string expandedQuery;  // converse2 synonym-expanded form
};
// Hybrid retrieval + dedupe (same source/heading), per-source diversity
// cap, score threshold, evidence-token trimming at sentence boundaries.
Retrieval retrieve(const copilot::HybridIndex& index,
                   const std::string& query, const TierPlan& plan,
                   double minScore = 0.06);
// Extractive answer from the same evidence (best-overlap sentence per
// source, cited). This is the always-available, grounded baseline.
std::string extractiveAnswer(const std::string& query,
                             const std::vector<Evidence>& evidence);
std::vector<copilot::Citation> citationsOf(
    const std::vector<Evidence>& evidence);

using HistoryTurn = std::pair<std::string, std::string>;  // user, assistant
struct PromptAssembly {
    std::string prompt;
    std::size_t promptTokensEst = 0;
    std::size_t evidenceUsed = 0;
    std::size_t historyTurnsUsed = 0;
    bool truncated = false;  // evidence/history dropped to fit context
};
// Budget accounting: system + evidence (rank order) + history (newest
// first) + question + reply reserve must fit plan.contextTokens.
PromptAssembly assemblePrompt(const std::string& question,
                              const std::vector<Evidence>& evidence,
                              const std::vector<HistoryTurn>& history,
                              const TierPlan& plan,
                              const std::string& lang = "en");
// LM output gate: citations exist & present, no number absent from the
// evidence/question, no physical-output vocabulary (IT/EN), non-empty,
// length cap. Empty result = accepted.
std::vector<std::string> validateGenerated(
    const std::string& text, const std::vector<Evidence>& evidence,
    const std::string& question, std::size_t maxChars = 4000);

struct AskOptions {
    std::string lang;  // "" = detect
    bool useLm = true;
    std::vector<HistoryTurn> history;
    CancelToken cancel;
    std::function<void(std::string_view)> onToken;
    double nowSeconds = 0;  // caller's clock (cache TTL); 0 = no expiry use
};
struct PipelineResult {
    std::string text;
    std::string language = "en";
    std::vector<copilot::Citation> citations;
    bool abstained = false;
    bool refused = false;       // safety route: physical output etc.
    bool degraded = false;      // LM wanted but extractive served
    bool lmUsed = false;
    bool cacheHit = false;
    AiTier tier = AiTier::RulesOnly;
    std::string backendId;
    double confidence = 0;
    std::size_t evidenceUsed = 0;
    std::size_t promptTokensEst = 0;
    std::size_t generatedTokens = 0;
    double latencyMs = 0;
    std::vector<std::string> notes;  // degrade/validation audit trail
};

struct RagPipelineConfig {
    std::size_t cacheEntries = 32;
    double cacheTtlSeconds = 300;
    double minScore = 0.06;
};
class RagPipeline {
public:
    using Config = RagPipelineConfig;
    RagPipeline(const copilot::HybridIndex* index, TierPlan plan,
                Config cfg = {});
    void setPlan(TierPlan plan);  // clears cache (answers are tier-bound)
    void setBackend(std::shared_ptr<ILmBackend> backend);
    [[nodiscard]] const TierPlan& plan() const { return plan_; }
    [[nodiscard]] std::size_t cacheSize() const { return cache_.size(); }
    void clearCache();
    // Never throws on user input; never emits intents.
    PipelineResult ask(const std::string& question,
                       const AskOptions& opts = {});

private:
    struct CacheEntry {
        PipelineResult result;
        double storedAt = 0;
    };
    const copilot::HybridIndex* index_;
    TierPlan plan_;
    Config cfg_;
    std::shared_ptr<ILmBackend> backend_;
    std::list<std::string> lru_;
    std::map<std::string, CacheEntry> cache_;
};

// ========================= low-power degrade ========================
enum class DegradeLevel { Full, Reduced, Minimal, RulesOnly, Emergency };
const char* toString(DegradeLevel l);

struct PowerState {
    PowerMode mode = PowerMode::Balanced;
    bool onBattery = false;
    int batteryPercent = -1;    // -1 unknown
    double thermal01 = 0;       // 0 cool .. 1 throttling hard
    double cpuLoad01 = 0;       // sustained show+OS load
    double freeRamMb = 0;       // 0 unknown
    bool liveShow = false;      // audience present: latency/threads strict
    int logicalCores = 4;
};
struct DegradeDecision {
    DegradeLevel level = DegradeLevel::Full;
    TierPlan plan;
    std::vector<std::string> reasons;
    [[nodiscard]] bool lmAllowed() const { return plan.lmAllowed; }
};
// Pure policy: worst pressure wins; plan shrinks monotonically with
// level (tier, context, RAG, reply, threads, streaming).
DegradeDecision evaluateDegrade(const TierPlan& base, const PowerState& power);

// Hysteresis: downgrade on the first bad sample; upgrade only after
// `upgradeSamples` consecutive better samples AND the cooldown elapsed.
struct DegradeGovernorConfig {
    int upgradeSamples = 3;
    double cooldownSeconds = 30;
};
class DegradeGovernor {
public:
    using Config = DegradeGovernorConfig;
    explicit DegradeGovernor(TierPlan base, Config cfg = {});
    DegradeDecision update(const PowerState& power, double nowSeconds);
    void setBasePlan(TierPlan base);
    [[nodiscard]] DegradeLevel level() const { return level_; }
    [[nodiscard]] int downgrades() const { return downgrades_; }
    [[nodiscard]] int upgrades() const { return upgrades_; }

private:
    TierPlan base_;
    Config cfg_;
    DegradeLevel level_ = DegradeLevel::Full;
    bool started_ = false;
    double lastChangeAt_ = 0;
    int betterStreak_ = 0;
    int downgrades_ = 0, upgrades_ = 0;
    DegradeDecision current_;
};

// Sustained slow generation / timeouts step the tier down; fast turns
// rebuild credit. Mirrors converse::PerfMonitor for the LM path.
class ThroughputMonitor {
public:
    void record(const GenerationResult& r);
    void recordTurn(double latencyMs, std::size_t generatedTokens,
                    bool timedOut = false);
    [[nodiscard]] double emaTokensPerSec() const { return emaTps_; }
    [[nodiscard]] int timeoutStreak() const { return timeoutStreak_; }
    [[nodiscard]] bool shouldDegrade(const TierPlan& plan) const;
    // One step down (never below RulesOnly); resets the streaks.
    TierPlan degradedPlan(const TierPlan& plan);
    void reset();

private:
    double emaTps_ = 0;
    int samples_ = 0;
    int timeoutStreak_ = 0;
    int slowStreak_ = 0;
};
// Rough planning figure for the battery UI (mWh per reply).
double estimateEnergyMwh(const TierPlan& plan, std::size_t generatedTokens);

}  // namespace lumen::converse3
