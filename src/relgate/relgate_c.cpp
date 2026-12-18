#include "lumen/relgate/relgate_c.h"
#include "lumen/relgate/relgate.hpp"
int lumen_relgate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::relgate;
    Registry registry;
    registry.add(make_template("win-1.0", "Windows 1.0", "1.0.0"));
    int ready = 0; std::size_t passed = 0;
    for (const auto& record : registry.search(SearchFilter{})) {
        auto gate = evaluate(record);
        if (gate.ready) ++ready;
        passed += gate.passed;
    }
    auto hits = registry.search(SearchFilter{});
    auto encoded = registry.export_text();
    Registry restored;
    bool codec = restored.import_text(encoded, ImportMode::Replace)
        && restored.export_text() == encoded;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(required_criteria().size());
    out[2]=static_cast<double>(ready);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=static_cast<double>(passed);
    out[6]=codec?1.0:0.0;
    return 7;
}
