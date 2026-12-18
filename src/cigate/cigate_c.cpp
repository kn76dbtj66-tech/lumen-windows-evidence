#include "lumen/cigate/cigate_c.h"
#include "lumen/cigate/cigate.hpp"
int lumen_cigate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::cigate;
    Registry registry;
    auto workflow = registry.make_from_template("windows-first", "ci-windows");
    if (!workflow.has_value() && !registry.presets().empty())
        workflow = registry.make_from_template(registry.presets().begin()->first, "ci-windows");
    if (workflow.has_value()) registry.add_workflow(*workflow);
    int ready = 0; bool ci_ran = false;
    for (const auto& entry : registry.workflows()) {
        auto readiness = evaluate_first_run(entry.second, registry);
        if (readiness.ready) ++ready;
        ci_ran = ci_ran || readiness.ci_ran;
    }
    auto hits = registry.search(SearchOptions{});
    auto encoded = registry.export_text();
    Registry restored;
    auto imported = restored.import_text(encoded, false);
    bool codec = imported.ok && restored.export_text() == encoded;
    out[0]=static_cast<double>(registry.workflows().size());
    out[1]=static_cast<double>(registry.presets().size());
    out[2]=static_cast<double>(ready);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=ci_ran?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
