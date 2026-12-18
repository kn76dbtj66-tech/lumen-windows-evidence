#include "lumen/setdata/setdata_c.h"
#include "lumen/setdata/setdata.hpp"
int lumen_setdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::setdata;
    Dataset dataset; dataset.id="synthetic-shows"; dataset.name="Synthetic Shows";
    dataset.description="Demo metadata only";
    dataset.provenance={{"mode","synthetic-demo"},{"source","local-synthetic"},{"created_by","lumen"},{"created_at","2026-12-18"},{"license","original"}};
    dataset.schema={{"title",ValueType::Text,true},{"bpm",ValueType::Integer,false},{"style",ValueType::Text,false}};
    dataset.records={{"r1",{{"title","Night Drive"},{"bpm","128"},{"style","house"}}},
                     {"r2",{{"title","Teatro Lento"},{"bpm","72"},{"style","theatre"}}}};
    Registry registry; std::string error;
    registry.add_dataset(dataset, &error);
    Preset preset; preset.id="show-meta"; preset.name="Show Metadata"; preset.schema=dataset.schema;
    registry.add_preset(preset, &error);
    auto hits = search_records(dataset, "night");
    auto encoded = encode_profile(dataset, &error);
    auto decoded = encoded ? decode_profile(*encoded, &error) : std::optional<Dataset>{};
    bool codec = decoded && decoded->records.size() == dataset.records.size();
    out[0]=static_cast<double>(registry.manifests().size());
    out[1]=static_cast<double>(registry.presets().size());
    out[2]=static_cast<double>(dataset.records.size());
    out[3]=static_cast<double>(dataset.schema.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=encoded?static_cast<double>(encoded->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
