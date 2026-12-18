#include "lumen/datainter/datainter_c.h"
#include "lumen/datainter/datainter.hpp"
int lumen_datainter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::datainter;
    Registry registry;
    registry.add_dataset(DatasetMetadata{"ds1","Synthetic shows","local","original","metadata only"});
    registry.add_sample(SampleMetadata{"s1","ds1","warm",{"warm"},SampleSplit::train,false});
    registry.add_sample(SampleMetadata{"s2","ds1","beam",{"beam"},SampleSplit::validation,false});
    registry.add_sample(SampleMetadata{"s3","ds1","cap",{"safety"},SampleSplit::test,false});
    registry.select("s1"); registry.select("s2", true);
    auto status = registry.dataset_status("ds1");
    auto encoded = encode_profile(registry.profile());
    auto decoded = decode_profile(encoded);
    out[0] = static_cast<double>(registry.dataset_count());
    out[1] = static_cast<double>(registry.sample_count());
    out[2] = static_cast<double>(registry.selection_count());
    out[3] = static_cast<double>(registry.filtered_samples().size());
    out[4] = status && status->training_blocked ? 1.0 : 0.0;
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.has_value() && encode_profile(*decoded) == encoded ? 1.0 : 0.0;
    return 7;
}
