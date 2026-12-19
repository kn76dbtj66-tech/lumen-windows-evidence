// converse3: LM backend abstraction (mock / legacy adapter / llama.cpp shell).
#include "lumen/converse3/converse3.hpp"

#include <algorithm>
#include <cmath>
#include <exception>

namespace lumen::converse3 {
namespace {
void noteResult(BackendHealth& h, const GenerationResult& r) {
    h.lastLatencyMs = r.latencyMs;
    if (r.ok()) {
        h.consecutiveFailures = 0;
        if (r.latencyMs > 0 && r.generatedTokens > 0) {
            const double tps =
                r.generatedTokens / (r.latencyMs / 1000.0);
            h.emaTokensPerSec = h.emaTokensPerSec == 0
                                    ? tps
                                    : 0.7 * h.emaTokensPerSec + 0.3 * tps;
        }
    } else {
        ++h.consecutiveFailures;
    }
}
GenerationResult unavailable(const std::string& why) {
    GenerationResult r;
    r.finish = FinishReason::Unavailable;
    r.error = why;
    return r;
}
}  // namespace

const char* toString(FinishReason r) {
    switch (r) {
        case FinishReason::Stop: return "stop";
        case FinishReason::MaxTokens: return "max_tokens";
        case FinishReason::Timeout: return "timeout";
        case FinishReason::Cancelled: return "cancelled";
        case FinishReason::Error: return "error";
        case FinishReason::Unavailable: return "unavailable";
    }
    return "error";
}

// ------------------------------- mock -------------------------------
MockLmBackend::MockLmBackend(ModelDescriptor desc,
                             std::vector<GenerationResult> script)
    : desc_(std::move(desc)), script_(std::move(script)) {
    if (desc_.id.empty()) {
        desc_.id = "mock-0.5b-q4";
        desc_.name = "deterministic mock";
        desc_.paramsB = 0.5;
        desc_.quant = QuantFormat::Q4_K_M;
        desc_.contextTokens = 4096;
        desc_.verified = true;
    }
}
void MockLmBackend::pushText(std::string text, double latencyMs) {
    GenerationResult r;
    r.text = std::move(text);
    r.finish = FinishReason::Stop;
    r.latencyMs = latencyMs;
    r.generatedTokens = std::max<std::size_t>(1, r.text.size() / 4);
    script_.push_back(std::move(r));
}
std::string MockLmBackend::id() const { return "mock:" + desc_.id; }
bool MockLmBackend::load() {
    if (!available_) return false;
    loaded_ = true;
    ++loadCount_;
    return true;
}
GenerationResult MockLmBackend::generate(const GenerationRequest& req,
                                         const CancelToken& cancel) {
    requests_.push_back(req);
    GenerationResult r;
    if (!available_) {
        r = unavailable("mock backend marked unavailable");
    } else if (cancel.cancelled()) {
        r.finish = FinishReason::Cancelled;
        r.error = "cancelled before generation";
    } else if (script_.empty()) {
        r = unavailable("mock backend has no scripted response");
    } else {
        r = script_[std::min(next_, script_.size() - 1)];
        ++next_;
        if (r.promptTokens == 0)
            r.promptTokens = (req.systemPrompt.size() + req.prompt.size()) / 4;
        // Honour the request deadline like a real backend would.
        if (req.timeoutMs > 0 && r.latencyMs > req.timeoutMs) {
            r.finish = FinishReason::Timeout;
            r.error = "generation exceeded deadline";
            r.text.clear();
        }
        if (r.ok() && req.maxTokens > 0 &&
            r.generatedTokens > req.maxTokens) {
            r.generatedTokens = req.maxTokens;
            r.finish = FinishReason::MaxTokens;
        }
        for (const auto& stop : req.stopSequences) {
            if (stop.empty()) continue;
            const auto pos = r.text.find(stop);
            if (pos != std::string::npos) r.text.erase(pos);
        }
        if (r.ok() && req.onToken) {  // stream in word-ish chunks
            std::size_t i = 0;
            while (i < r.text.size()) {
                if (cancel.cancelled()) {
                    r.finish = FinishReason::Cancelled;
                    r.error = "cancelled during streaming";
                    break;
                }
                std::size_t j = r.text.find(' ', i);
                j = j == std::string::npos ? r.text.size() : j + 1;
                req.onToken(std::string_view(r.text).substr(i, j - i));
                i = j;
            }
        }
    }
    noteResult(health_, r);
    return r;
}
BackendHealth MockLmBackend::health() const {
    BackendHealth h = health_;
    h.available = available_;
    h.loaded = loaded_;
    h.detail = available_ ? "mock (deterministic, no model)" : "mock off";
    return h;
}

// ---------------------------- unavailable ---------------------------
GenerationResult UnavailableBackend::generate(const GenerationRequest&,
                                              const CancelToken&) {
    return unavailable("no local LM: rules/extractive path");
}
BackendHealth UnavailableBackend::health() const {
    BackendHealth h;
    h.detail = "rules/extractive only";
    return h;
}

// ------------------------------ legacy ------------------------------
LegacyLmBackend::LegacyLmBackend(std::shared_ptr<copilot::LocalLm> lm,
                                 ModelDescriptor desc)
    : lm_(std::move(lm)), desc_(std::move(desc)) {
    if (desc_.id.empty()) desc_.id = "legacy-local-lm";
}
std::string LegacyLmBackend::id() const { return "legacy:" + desc_.id; }
bool LegacyLmBackend::available() const {
    return lm_ && lm_->available();
}
GenerationResult LegacyLmBackend::generate(const GenerationRequest& req,
                                           const CancelToken& cancel) {
    GenerationResult r;
    if (!available()) {
        r = unavailable("legacy LocalLm unavailable");
    } else if (cancel.cancelled()) {
        r.finish = FinishReason::Cancelled;
        r.error = "cancelled before generation";
    } else {
        try {
            const std::string prompt =
                req.systemPrompt.empty()
                    ? req.prompt
                    : req.systemPrompt + "\n" + req.prompt;
            r.text = lm_->generate(prompt, req.maxTokens);
            r.finish = FinishReason::Stop;
            r.promptTokens = prompt.size() / 4;
            r.generatedTokens = std::max<std::size_t>(1, r.text.size() / 4);
            if (req.onToken && !r.text.empty()) req.onToken(r.text);
        } catch (const std::exception& e) {
            r.finish = FinishReason::Error;
            r.error = e.what();
            r.text.clear();
        }
    }
    noteResult(health_, r);
    return r;
}
BackendHealth LegacyLmBackend::health() const {
    BackendHealth h = health_;
    h.available = available();
    h.loaded = h.available;
    h.detail = h.available ? "legacy copilot::LocalLm"
                           : "legacy LocalLm unavailable";
    return h;
}

// ----------------------------- llama.cpp ----------------------------
LlamaCppBackend::LlamaCppBackend(ModelDescriptor desc, FileProbe fileExists,
                                 HashProbe hashMatches)
    : desc_(std::move(desc)),
      fileExists_(std::move(fileExists)),
      hashMatches_(std::move(hashMatches)) {}
std::string LlamaCppBackend::id() const { return "llamacpp:" + desc_.id; }
bool LlamaCppBackend::available() const {
    if (!compiledIn()) return false;  // library not linked in this build
    if (!validateDescriptor(desc_).ok) return false;
    if (desc_.localPath.empty() || !fileExists_ ||
        !fileExists_(desc_.localPath))
        return false;
    if (!hashMatches_ || !hashMatches_(desc_.localPath, desc_.sha256))
        return false;  // unverified GGUF is never loaded
    return true;
}
bool LlamaCppBackend::load() {
    loaded_ = available();
    return loaded_;
}
GenerationResult LlamaCppBackend::generate(const GenerationRequest&,
                                           const CancelToken& cancel) {
    GenerationResult r;
    if (cancel.cancelled()) {
        r.finish = FinishReason::Cancelled;
        r.error = "cancelled before generation";
    } else if (!compiledIn()) {
        r = unavailable(
            "llama.cpp not linked (LUMEN_WITH_LLAMACPP off); "
            "extractive path serves");
    } else if (!available()) {
        r = unavailable("no checksum-verified local GGUF model");
    } else {
        // Linked build: real inference lands here behind this same
        // contract (context from descriptor, threads/timeout from the
        // request). Until that integration exists, fail closed.
        r.finish = FinishReason::Error;
        r.error = "llama.cpp inference not yet integrated";
    }
    noteResult(health_, r);
    return r;
}
BackendHealth LlamaCppBackend::health() const {
    BackendHealth h = health_;
    h.available = available();
    h.loaded = loaded_;
    h.detail = !compiledIn() ? "llama.cpp not linked"
               : h.available ? "verified GGUF present"
                             : "no verified GGUF";
    return h;
}

// ------------------------------ registry ----------------------------
void BackendRegistry::add(std::shared_ptr<ILmBackend> backend) {
    if (backend) backends_.push_back(std::move(backend));
}
BackendRegistry::Pick BackendRegistry::pick(const TierPlan& plan,
                                            double freeRamMb) {
    Pick out;
    if (!plan.lmAllowed) {
        out.skipped.push_back("plan: LM not allowed at this tier/power");
        return out;
    }
    for (auto& b : backends_) {
        if (!b->available()) {
            out.skipped.push_back(b->id() + ": unavailable");
            continue;
        }
        if (!descriptorFitsPlan(b->descriptor(), plan, freeRamMb)) {
            out.skipped.push_back(b->id() + ": does not fit tier plan");
            continue;
        }
        if (!b->loaded() && !b->load()) {
            out.skipped.push_back(b->id() + ": load failed");
            continue;
        }
        out.backend = b;
        return out;
    }
    return out;
}

}  // namespace lumen::converse3
