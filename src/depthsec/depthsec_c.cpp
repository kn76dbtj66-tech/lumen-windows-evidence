#include "lumen/depthsec/depthsec_c.h"
#include "lumen/depthsec/depthsec.hpp"
int lumen_depthsec_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::depthsec;
    Registry registry;
    for (const auto& templ : section_templates()) {
        auto section = make_from_template(templ.id, templ.id);
        if (section.has_value()) registry.upsert(*section);
    }
    int ready = 0; bool evidence = false;
    for (const auto& section : registry.sections()) {
        auto closure = evaluate_closure(section);
        if (closure.ready) ++ready;
        evidence = evidence || closure.windows_evidence_present;
    }
    auto hits = search(registry, SearchOptions{});
    auto encoded = export_registry(registry);
    Registry restored; std::string error;
    bool codec = import_registry(restored, encoded, ImportMode::replace, &error)
        && export_registry(restored) == encoded;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(section_templates().size());
    out[2]=static_cast<double>(ready);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=evidence?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
