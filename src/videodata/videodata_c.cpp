#include "lumen/videodata/videodata_c.h"
#include "lumen/videodata/videodata.hpp"
int lumen_videodata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::videodata;
    VideoDocument doc; doc.title="Demo Show";
    VideoLayer layer; layer.id="bg"; layer.name="Background"; layer.source="demo";
    layer.first_frame=0; layer.last_frame=900; layer.stack_order=0;
    (void)doc.layers.insert(layer);
    (void)doc.presets.insert({"hd30", doc.profile});
    (void)doc.templates.insert({"starter", doc.profile, {layer}});
    std::string error;
    auto encoded = export_document(doc, &error);
    VideoDocument restored;
    bool codec = !encoded.empty() && import_document(encoded, restored, &error) &&
                 restored.layers.size()==doc.layers.size();
    out[0]=static_cast<double>(doc.layers.size());
    out[1]=static_cast<double>(doc.presets.size());
    out[2]=static_cast<double>(doc.templates.size());
    out[3]=static_cast<double>(doc.profile.width);
    out[4]=static_cast<double>(doc.profile.height);
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}
