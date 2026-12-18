// Coordinator C ABI for Luna Max S41.09 conversation memory.
#include "lumen/convmem/convmem.hpp"
using namespace lumen::convmem;
extern "C" {
int lumen_convmem_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    ConversationMemory mem(1000);
    Preference p; p.tier = Tier::LongTerm; p.category = Category::Profile;
    p.key = "profile"; p.value = "theatre"; p.provenance = "user-explicit";
    p.confidence = 1.0; p.explicit_choice = true;
    auto r1 = mem.remember(p);
    Preference s = p; s.tier = Tier::Session; s.value = "club";
    (void)mem.remember(s);
    auto eff = mem.effective("profile");
    Preference secret; secret.key = "api_key"; secret.value = "sk-secret-value"; secret.provenance = "user"; secret.confidence = 1.0;
    auto rsec = mem.remember(secret);
    std::string ser = mem.serialize();
    auto rt = ConversationMemory::deserialize(ser);
    bool forgot = mem.forget_item("profile", Tier::Session);
    auto eff2 = mem.effective("profile");
    out[0] = r1 == StoreResult::Stored ? 1 : 0;
    out[1] = eff && eff->value == "club" ? 1 : 0;
    out[2] = rsec == StoreResult::SecretRejected ? 1 : 0;
    out[3] = rt.has_value() ? 1 : 0;
    out[4] = forgot ? 1 : 0;
    out[5] = eff2 && eff2->value == "theatre" ? 1 : 0;
    out[6] = static_cast<double>(mem.size());
    return 7;
}
}
