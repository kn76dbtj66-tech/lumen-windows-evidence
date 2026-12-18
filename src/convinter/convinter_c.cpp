#include "lumen/convinter/convinter_c.h"
#include "lumen/convinter/convinter.hpp"
int lumen_convinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::convinter;
    Store store;
    auto conv = store.create_conversation("Show setup");
    auto first = store.add_message(conv, Role::user, "Teatro, wash blu lenti", 1);
    auto second = store.add_message(conv, Role::assistant, "Pronto, Director in attesa", 2);
    SearchFilter filter; filter.query = "wash";
    auto hits = store.search(filter);
    store.set_selection({first, second});
    auto pinned = store.batch_pin(true);
    auto encoded = encode_profile(store.profile());
    auto decoded = decode_profile(encoded);
    out[0]=static_cast<double>(store.conversation_ids().size());
    out[1]=static_cast<double>(store.message_ids().size());
    out[2]=static_cast<double>(hits.size());
    out[3]=static_cast<double>(store.selected_ids().size());
    out[4]=static_cast<double>(pinned);
    out[5]=static_cast<double>(encoded.size());
    out[6]=decoded.has_value() && encode_profile(*decoded)==encoded?1.0:0.0;
    return 7;
}
