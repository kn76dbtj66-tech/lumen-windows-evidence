#include "lumen/safegate/safegate_c.h"
#include "lumen/safegate/safegate.hpp"
int lumen_safegate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::safegate;
    SafetyGate gate(Mode::demo);
    SafetyRecord record;
    record.id = "virtual-1"; record.adapter = "virtual";
    gate.register_adapter(record);
    int allowed = 0; bool output = false;
    for (const auto& entry : gate.list()) {
        if (gate.evaluate(entry.id).allowed) ++allowed;
        output = output || entry.output_enabled;
    }
    auto hits = gate.search(SearchOptions{});
    auto encoded = gate.export_all();
    SafetyGate restored(Mode::demo);
    std::vector<std::string> errors;
    bool codec = restored.import_all(encoded, &errors)
        && restored.export_all() == encoded;
    out[0]=static_cast<double>(gate.list().size());
    out[1]=static_cast<double>(SafetyGate::preset_names().size());
    out[2]=static_cast<double>(allowed);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=output?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
