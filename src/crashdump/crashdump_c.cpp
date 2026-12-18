// Coordinator C ABI for Luna Max S33.05 crash-dump analysis.
#include "lumen/crashdump/crashdump.hpp"
using namespace lumen::crashdump;
extern "C" {
int lumen_crashdump_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Report r;
    r.id = "crash-1"; r.timestamp_utc = "2026-12-17T18:00:00Z";
    r.process = "Lumen";
    r.exception = {"SIGSEGV", "SEGV_MAPERR", "null dereference at 0x0"};
    Thread t; t.id = 1; t.name = "main";
    t.frames = {{"lumen_core", 0x1234, ""}, {"lumen_ui", 0x5678, ""}};
    r.threads = {t};
    r.last_logs = {"user antonio@example.com opened /home/antonio/show.lumen",
                   "api_key=sk-secret"};
    SymbolTable syms = {{"lumen_core", 0x1000, 0x2000, "ShowEngine::tick"},
                        {"lumen_ui", 0x5000, 0x6000, "PageAudio::paint"}};
    Report sym = symbolicate(r, syms);
    Classification cls = classify(sym);
    std::string fp1 = fingerprint(sym);
    std::string fp2 = fingerprint(sym);
    PrivacyOptions priv; priv.sensitive_values = {"sk-secret"};
    std::string json = export_json(sym, priv);
    bool redacted = json.find("sk-secret") == std::string::npos &&
                    json.find("antonio@example.com") == std::string::npos;
    out[0] = sym.threads[0].frames[0].symbol == "ShowEngine::tick" ? 1 : 0;
    out[1] = static_cast<double>(static_cast<int>(cls.cause));
    out[2] = cls.confidence;
    out[3] = fp1 == fp2 && !fp1.empty() ? 1 : 0;
    out[4] = redacted ? 1 : 0;
    out[5] = static_cast<double>(json.size());
    out[6] = static_cast<double>(cls.evidence.size());
    return 7;
}
}
