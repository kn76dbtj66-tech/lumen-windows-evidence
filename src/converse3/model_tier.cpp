// converse3: quantized model tiers, descriptor validation, selection.
#include "lumen/converse3/converse3.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace lumen::converse3 {
namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower((unsigned char)c));
    return s;
}
bool isHex64(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s)
        if (!std::isxdigit((unsigned char)c)) return false;
    return true;
}
}  // namespace

const char* toString(QuantFormat q) {
    switch (q) {
        case QuantFormat::None: return "none";
        case QuantFormat::Q2_K: return "Q2_K";
        case QuantFormat::Q3_K_M: return "Q3_K_M";
        case QuantFormat::Q4_K_M: return "Q4_K_M";
        case QuantFormat::Q5_K_M: return "Q5_K_M";
        case QuantFormat::Q8_0: return "Q8_0";
        case QuantFormat::F16: return "F16";
    }
    return "none";
}
std::optional<QuantFormat> quantFromString(const std::string& s) {
    const std::string v = lower(s);
    if (v == "none" || v == "rules") return QuantFormat::None;
    if (v == "q2_k" || v == "q2") return QuantFormat::Q2_K;
    if (v == "q3_k_m" || v == "q3") return QuantFormat::Q3_K_M;
    if (v == "q4_k_m" || v == "q4" || v == "q4_0") return QuantFormat::Q4_K_M;
    if (v == "q5_k_m" || v == "q5") return QuantFormat::Q5_K_M;
    if (v == "q8_0" || v == "q8") return QuantFormat::Q8_0;
    if (v == "f16" || v == "fp16") return QuantFormat::F16;
    return std::nullopt;
}
double bitsPerWeight(QuantFormat q) {
    switch (q) {
        case QuantFormat::None: return 0;
        case QuantFormat::Q2_K: return 2.6;
        case QuantFormat::Q3_K_M: return 3.9;
        case QuantFormat::Q4_K_M: return 4.8;
        case QuantFormat::Q5_K_M: return 5.7;
        case QuantFormat::Q8_0: return 8.5;
        case QuantFormat::F16: return 16.0;
    }
    return 0;
}
double estimateWeightsMb(double paramsB, QuantFormat q) {
    if (paramsB <= 0 || q == QuantFormat::None) return 0;
    return paramsB * 1000.0 * bitsPerWeight(q) / 8.0;
}
double estimateKvCacheMb(double paramsB, std::size_t contextTokens) {
    if (paramsB <= 0 || contextTokens == 0) return 0;
    return (static_cast<double>(contextTokens) / 1024.0) *
           (6.0 + 6.0 * paramsB);
}
double estimateResidentMb(double paramsB, QuantFormat q,
                          std::size_t contextTokens) {
    if (paramsB <= 0 || q == QuantFormat::None) return 16;  // rules path
    return (estimateWeightsMb(paramsB, q) +
            estimateKvCacheMb(paramsB, contextTokens)) *
           1.15;
}

copilot::Validation validateDescriptor(const ModelDescriptor& d) {
    copilot::Validation v;
    if (d.id.empty()) v.errors.push_back("model id is empty");
    if (d.paramsB <= 0) v.errors.push_back("paramsB must be > 0");
    if (d.quant == QuantFormat::None)
        v.errors.push_back("quantization is none (not a model)");
    if (d.contextTokens < 512)
        v.errors.push_back("context below 512 tokens");
    if (d.sha256.empty())
        v.errors.push_back("sha256 not pinned: model cannot be trusted");
    else if (!isHex64(d.sha256))
        v.errors.push_back("sha256 is not 64 hex chars");
    if (d.license.empty()) v.errors.push_back("licence not recorded");
    if (d.fileSizeMb > 0 && d.paramsB > 0 &&
        d.quant != QuantFormat::None) {
        const double est = estimateWeightsMb(d.paramsB, d.quant);
        if (est > 0 && std::abs(d.fileSizeMb - est) / est > 0.35)
            v.errors.push_back(
                "file size inconsistent with params x quantization");
    }
    if (!d.verified)
        v.warnings.push_back("checksum not yet verified on disk");
    if (d.localPath.empty())
        v.warnings.push_back("no local path (template / not installed)");
    if (!d.instructionTuned)
        v.warnings.push_back("base model: grounded rephrase quality risk");
    v.ok = v.errors.empty();
    return v;
}

std::vector<ModelDescriptor> catalogTemplates() {
    auto make = [](const char* id, double params, QuantFormat q,
                   std::size_t ctx) {
        ModelDescriptor d;
        d.id = id;
        d.name = id;
        d.paramsB = params;
        d.quant = q;
        d.contextTokens = ctx;
        d.languages = {"it", "en"};
        return d;  // no url/path/sha: classes, not downloads
    };
    return {make("tiny-0.5b-q4", 0.5, QuantFormat::Q4_K_M, 4096),
            make("small-1.5b-q4", 1.5, QuantFormat::Q4_K_M, 8192),
            make("medium-3b-q4", 3.0, QuantFormat::Q4_K_M, 16384),
            make("large-7b-q4", 7.0, QuantFormat::Q4_K_M, 32768),
            make("small-1.5b-q8", 1.5, QuantFormat::Q8_0, 8192),
            make("tiny-0.5b-q8", 0.5, QuantFormat::Q8_0, 4096)};
}

TierPlan planForTier(AiTier tier, int logicalCores) {
    TierPlan p;
    p.tier = tier;
    const int cores = std::max(1, logicalCores);
    // Leave at least half the machine (and >=1 core) to show/render.
    p.threads = std::max(1, cores / 2);
    switch (tier) {
        case AiTier::Off:
        case AiTier::RulesOnly:
            p.quant = QuantFormat::None;
            p.ragChunks = 5;
            p.evidenceTokens = 0;  // extractive: not prompt-bound
            p.ramBudgetMb = 16;
            p.threads = 1;
            break;
        case AiTier::Tiny:
            p.quant = QuantFormat::Q4_K_M; p.paramsB = 0.5;
            p.contextTokens = 4096; p.ragChunks = 3;
            p.evidenceTokens = 1200; p.maxReplyTokens = 192;
            p.timeoutMs = 8000; p.ramBudgetMb = 450;
            p.minTokensPerSec = 8; p.lmAllowed = true;
            p.streamingAllowed = true;
            break;
        case AiTier::Small:
            p.quant = QuantFormat::Q4_K_M; p.paramsB = 1.5;
            p.contextTokens = 8192; p.ragChunks = 5;
            p.evidenceTokens = 2600; p.maxReplyTokens = 320;
            p.timeoutMs = 12000; p.ramBudgetMb = 1200;
            p.minTokensPerSec = 6; p.lmAllowed = true;
            p.streamingAllowed = true;
            break;
        case AiTier::Medium:
            p.quant = QuantFormat::Q4_K_M; p.paramsB = 3.0;
            p.contextTokens = 16384; p.ragChunks = 6;
            p.evidenceTokens = 4200; p.maxReplyTokens = 512;
            p.timeoutMs = 15000; p.ramBudgetMb = 2600;
            p.minTokensPerSec = 5; p.lmAllowed = true;
            p.streamingAllowed = true;
            break;
        case AiTier::Large:
            p.quant = QuantFormat::Q4_K_M; p.paramsB = 7.0;
            p.contextTokens = 32768; p.ragChunks = 8;
            p.evidenceTokens = 6000; p.maxReplyTokens = 768;
            p.timeoutMs = 20000; p.ramBudgetMb = 5600;
            p.minTokensPerSec = 4; p.lmAllowed = true;
            p.streamingAllowed = true;
            break;
    }
    if (p.lmAllowed) p.threads = std::min(p.threads, 8);
    return p;
}

QuantFormat chooseQuant(double paramsB, double ramBudgetMb,
                        std::size_t contextTokens) {
    const QuantFormat bestFirst[] = {QuantFormat::F16, QuantFormat::Q8_0,
                                     QuantFormat::Q5_K_M, QuantFormat::Q4_K_M,
                                     QuantFormat::Q3_K_M, QuantFormat::Q2_K};
    for (QuantFormat q : bestFirst)
        if (estimateResidentMb(paramsB, q, contextTokens) <= ramBudgetMb)
            return q;
    return QuantFormat::None;
}

bool descriptorFitsPlan(const ModelDescriptor& d, const TierPlan& plan,
                        double freeRamMb) {
    if (!plan.lmAllowed || d.paramsB <= 0 ||
        d.quant == QuantFormat::None)
        return false;
    const std::size_t ctx = std::min(d.contextTokens, plan.contextTokens);
    const double resident = estimateResidentMb(d.paramsB, d.quant, ctx);
    if (resident > plan.ramBudgetMb) return false;
    if (freeRamMb > 0 && resident > freeRamMb) return false;
    return true;
}

ModelSelection selectModel(const std::vector<ModelDescriptor>& available,
                           const HardwareInfo& hw, PowerMode power,
                           double thermal01) {
    ModelSelection sel;
    sel.ceiling = perfprofile::selectAiTier(hw, power, thermal01);
    sel.reasons.push_back(std::string("hardware/power ceiling: ") +
                          perfprofile::aiTierName(sel.ceiling));
    const int cores = hw.logicalCores > 0 ? hw.logicalCores : 4;
    const double freeMb =
        hw.ramAvailableGB > 0 ? hw.ramAvailableGB * 1024.0 : 0;
    for (int i = static_cast<int>(sel.ceiling);
         i >= static_cast<int>(AiTier::Tiny); --i) {
        TierPlan plan = planForTier(static_cast<AiTier>(i), cores);
        const ModelDescriptor* best = nullptr;
        for (const auto& d : available) {
            if (!d.verified) continue;  // unverified file: never load
            if (!validateDescriptor(d).ok) continue;
            if (!descriptorFitsPlan(d, plan, freeMb)) continue;
            if (!best || d.paramsB > best->paramsB) best = &d;
        }
        if (best) {
            sel.model = *best;
            sel.plan = plan;
            sel.plan.quant = best->quant;
            sel.plan.paramsB = best->paramsB;
            sel.plan.contextTokens =
                std::min(plan.contextTokens, best->contextTokens);
            sel.degraded = static_cast<AiTier>(i) != sel.ceiling;
            sel.reasons.push_back("selected verified local model " +
                                  best->id + " (" + toString(best->quant) +
                                  ")");
            if (sel.degraded)
                sel.reasons.push_back(
                    "no verified model fits the ceiling tier; stepped down");
            return sel;
        }
    }
    sel.plan = planForTier(AiTier::RulesOnly, cores);
    sel.degraded = sel.ceiling != AiTier::RulesOnly;
    sel.reasons.push_back(
        "no verified local model fits: rules/extractive path (complete)");
    return sel;
}

std::string serializePlan(const TierPlan& p) {
    char buf[640];
    std::snprintf(buf, sizeof(buf),
                  "tier=%s\nquant=%s\nparams_b=%.2f\ncontext_tokens=%zu\n"
                  "rag_chunks=%zu\nevidence_tokens=%zu\nmax_reply_tokens=%zu\n"
                  "threads=%d\ntimeout_ms=%.0f\ntemperature=%.2f\n"
                  "ram_budget_mb=%.0f\nlm_allowed=%d\nstreaming=%d\n",
                  perfprofile::aiTierName(p.tier), toString(p.quant),
                  p.paramsB, p.contextTokens, p.ragChunks, p.evidenceTokens,
                  p.maxReplyTokens, p.threads, p.timeoutMs, p.temperature,
                  p.ramBudgetMb, p.lmAllowed ? 1 : 0,
                  p.streamingAllowed ? 1 : 0);
    return buf;
}

}  // namespace lumen::converse3
