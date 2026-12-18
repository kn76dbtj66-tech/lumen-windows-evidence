#include "lumen/testinter/testinter_c.h"
#include "lumen/testinter/testinter.hpp"
int lumen_testinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::testinter;
    ResultRegistry registry;
    registry.upsert(Result{"unit-1","Registry basics","core",ResultKind::Test,Status::Pass,std::nullopt,{"core"}});
    registry.upsert(Result{"bench-1","Search timing","perf",ResultKind::Benchmark,Status::Pass,2.5,{"fast"}});
    registry.upsert(Result{"sec-1","Profile decode","security",ResultKind::Security,Status::Fail,std::nullopt,{}});
    Filter filter; filter.query="SEARCH"; filter.kind=ResultKind::Benchmark;
    auto hits = registry.search(filter);
    std::vector<std::string> batch{"unit-1","sec-1","unit-1","missing"};
    auto visited = registry.batch_set_status(batch, Status::Skip);
    SelectionModel selection; std::vector<std::string> visible{"alpha","beta","gamma"};
    selection.select_range("alpha","gamma",visible);
    AccessibilityHooks hooks; hooks.focus("alpha"); hooks.announce("3 selected");
    Profile profile; profile.query="search"; profile.focused_id="alpha"; profile.selected_ids=selection.selected();
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded);
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(hits.size());
    out[2]=static_cast<double>(visited);
    out[3]=static_cast<double>(selection.selected().size());
    out[4]=static_cast<double>(hooks.events().size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=decoded.has_value() && encode_profile(*decoded)==encoded?1.0:0.0;
    return 7;
}
