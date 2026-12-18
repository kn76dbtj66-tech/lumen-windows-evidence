#pragma once
// LUMEN Copilot core (C++ mirror of ai/copilot/, same contract).
//
// Local RAG over docs/manual/ledger chunks: TF-IDF cosine + BM25 fused by
// reciprocal rank; extractive cited answers with abstention; query
// understanding (IT/EN routing + entities); tool calling ONLY as validated
// draft intents (prepare group/cue/effect -> confirm -> apply -> undo,
// audited); error-code knowledge (LUMEN-Exxx, defined in ai/copilot);
// director-decision explanation; optional offline small-LM interface
// (llama.cpp pattern, never required, never auto-downloaded).
//
// Demo mode only: there is no physical-output tool and no direct mutation
// path. Applying a draft stores a virtual draft object for the console to
// consume through its own validated intent API (engine AiHookRegistry).
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::copilot {

// ---------------- chunks & hybrid index ----------------
struct Chunk {
    std::string id, source, heading, text;
    std::string kind = "doc";  // doc | manual | ledger | error
    int lineStart = 0, lineEnd = 0;
    [[nodiscard]] std::string citation() const;
};

// Heading-delimited markdown chunking with line ranges (paragraph packing).
std::vector<Chunk> chunkMarkdown(const std::string& source,
                                 const std::string& markdown,
                                 std::size_t maxChars = 1400);
// One chunk per ledger feature from ledger.json text (id/name/status/...).
std::vector<Chunk> chunkLedgerJson(const std::string& ledgerJson);

std::vector<std::string> tokenize(const std::string& text);  // fold+stem

struct Hit {
    std::size_t chunkIndex = 0;
    double score = 0, tfidf = 0, bm25 = 0;  // tfidf/bm25 include kind boost
};

class HybridIndex {
public:
    explicit HybridIndex(std::vector<Chunk> chunks);
    [[nodiscard]] std::vector<Hit> search(const std::string& query,
                                          std::size_t k = 5,
                                          const std::set<std::string>& kinds = {}) const;
    [[nodiscard]] const std::vector<Chunk>& chunks() const { return chunks_; }
    [[nodiscard]] std::size_t vocabSize() const { return postings_.size(); }

private:
    std::vector<Chunk> chunks_;
    std::vector<std::map<std::string, int>> docTf_;
    std::vector<int> docLen_;
    std::vector<std::map<std::string, double>> docVec_;
    std::map<std::string, double> idfBm25_, idfTfidf_;
    std::map<std::string, std::vector<std::size_t>> postings_;
    double avgLen_ = 0;
};

// ---------------- query understanding ----------------
enum class Route { Question, Status, Error, Action, ExplainDirector };
struct Understood {
    Route route = Route::Question;
    std::string language = "en";  // it | en
    std::vector<int> fixtureIds;
    std::optional<int> cue, group;
    std::optional<double> percent, hz, seconds;
    std::vector<std::string> colors;
    std::string featureId, errorCode;
    double confidence = 0.5;
};
Understood understand(const std::string& text);
const char* toString(Route r);

// ---------------- answer composer ----------------
struct Citation {
    int n = 0;
    std::string source, heading;
    int lineStart = 0, lineEnd = 0;
    double score = 0;
};
struct Answer {
    std::string text;
    std::vector<Citation> citations;
    double confidence = 0;
    bool abstained = false;
    std::vector<Hit> hits;
};
Answer composeAnswer(const HybridIndex& index, const std::string& query,
                     std::size_t k = 5);

// ---------------- validated draft intents ----------------
inline constexpr double kMaxStrobeHz = 3.0;
inline constexpr double kConfirmTtlSeconds = 120.0;

struct Intent {
    std::string tool;  // prepare_group | prepare_cue | prepare_effect
    std::string name;
    std::vector<int> fixtureIds;
    std::map<std::string, double> numbers;  // cue_number, intensity, ...
    std::map<std::string, std::string> strings;  // color, waveform, attribute
    std::string rationale, sourceText;
    double confidence = 0.8;
};
struct Validation {
    bool ok = false;
    std::vector<std::string> errors, warnings;
};
Validation validateIntent(const Intent& intent,
                          const std::set<int>& knownFixtureIds = {});
std::optional<Intent> parseIntent(const std::string& text);  // IT/EN grammar

enum class DraftState { Draft, Confirmed, Applied, Rejected, Undone, Expired };
struct Draft {
    std::string id;
    Intent intent;
    DraftState state = DraftState::Draft;
    Validation validation;
    std::string confirmToken;
    double expiresAt = 0;
    [[nodiscard]] std::string preview() const;
};
struct AuditEntry {
    double t = 0;
    std::string event, draftId, detail;
};

class DraftStore {
public:
    explicit DraftStore(std::set<int> knownFixtureIds = {},
                        std::function<double()> clock = nullptr);
    Draft& propose(Intent intent);
    // Single-use token; throws std::runtime_error on invalid draft.
    std::string requestConfirmation(const std::string& draftId);
    // Throws on bad/expired token or invalid draft; returns stored object
    // as "kind:name:fixtures" summary (console consumes the Draft itself).
    std::string confirmAndApply(const std::string& draftId,
                                const std::string& token);
    void reject(const std::string& draftId, const std::string& note = "");
    std::optional<std::string> undo();  // draft id undone, if any
    [[nodiscard]] const std::map<std::string, Draft>& drafts() const { return drafts_; }
    [[nodiscard]] const std::map<std::string, std::string>& applied() const { return applied_; }
    [[nodiscard]] const std::vector<AuditEntry>& audit() const { return audit_; }

private:
    Draft& get(const std::string& id);
    double now() const;
    std::set<int> known_;
    std::function<double()> clock_;
    std::map<std::string, Draft> drafts_;
    std::map<std::string, std::string> applied_;
    std::vector<std::pair<std::string, std::optional<std::string>>> undoStack_;
    std::vector<AuditEntry> audit_;
    std::uint64_t seq_ = 0;
};

// ---------------- error knowledge ----------------
struct ErrorInfo {
    std::string code, title, severity, meaning, doc;
    std::vector<std::string> causes, fixes;
};
const std::vector<ErrorInfo>& errorRegistry();
std::optional<ErrorInfo> lookupErrorCode(const std::string& text);
std::vector<ErrorInfo> searchErrors(const std::string& query, std::size_t k = 3);
std::string explainError(const ErrorInfo& e);

// ---------------- director explanation ----------------
// Mirrors lumen::audio LightingIntent + GuardedIntent fields (kept
// decoupled so copilot does not depend on the audio slice).
struct DirectorDecision {
    std::string section = "unknown", movement = "static",
                spatial = "full_stage", provenance, mode = "suggest";
    double sectionConfidence = 0, bpm = 0, energy = 0, intensity = 0,
           strobeHz = 0, confidence = 0;
    std::vector<std::string> palette, violations;
    bool blackout = false, manualOverride = false;
};
struct Explanation {
    std::string summary;
    std::vector<std::string> reasons, safety, counterfactuals;
    [[nodiscard]] std::string render(const std::string& lang = "en") const;
};
Explanation explainDirector(const DirectorDecision& d);

// ---------------- offline small-LM abstraction ----------------
// Optional-download pattern: explicit consent -> pinned URL -> SHA-256
// verify -> local GGUF -> llama.cpp. Nothing here downloads anything and
// the extractive path needs no model. A real llama.cpp backend is NOT
// bundled; LlamaCppLm reports unavailable until linked with
// LUMEN_WITH_LLAMACPP and given a verified model file (integration work).
struct ModelSpec {
    std::string name, url, sha256, license, quantization = "Q4_K_M";
    double sizeMb = 0;
};
class LocalLm {
public:
    virtual ~LocalLm() = default;
    [[nodiscard]] virtual bool available() const = 0;
    virtual std::string generate(const std::string& prompt,
                                 std::size_t maxTokens = 256) = 0;
};
class NullLm : public LocalLm {
public:
    [[nodiscard]] bool available() const override { return false; }
    std::string generate(const std::string&, std::size_t) override;
};
class LlamaCppLm : public LocalLm {
public:
    LlamaCppLm(std::string modelPath, ModelSpec spec)
        : modelPath_(std::move(modelPath)), spec_(std::move(spec)) {}
    [[nodiscard]] bool available() const override;
    std::string generate(const std::string& prompt, std::size_t maxTokens) override;

private:
    std::string modelPath_;
    ModelSpec spec_;
};
// LM output is untrusted: citations must exist, no physical-output prose.
std::vector<std::string> validateLmOutput(const std::string& text,
                                          const Answer& answer);
std::string groundedPrompt(const std::string& question, const Answer& answer);

}  // namespace lumen::copilot
