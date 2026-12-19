// Coordinator C ABI for Luna Max M10.04 OSC mapping.
#include "lumen/oscmap/oscmap.hpp"
using namespace lumen::oscmap;
extern "C" {
int lumen_oscmap_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    bool wild = address_matches("/exec/*/fader", "/exec/3/fader") &&
                !address_matches("/exec/*/fader", "/exec/3/go");
    MappingTable t;
    Mapping m; m.id = "f1"; m.address_pattern = "/exec/1/fader";
    m.action = {ActionKind::fader, "executor", 1};
    bool added = t.add(m).ok;
    OscMessage msg; msg.address = "/exec/1/fader"; msg.arguments = {0.75f};
    auto d = t.process(msg);
    MappingTable back;
    bool codec = MappingTable::decode(t.encode(), back).ok &&
                 back.mappings().size() == 1;
    out[0] = wild ? 1 : 0;
    out[1] = added ? 1 : 0;
    out[2] = static_cast<double>(d.actions.size());
    out[3] = d.actions.size() == 1 ? d.actions[0].value : -1;
    out[4] = static_cast<double>(t.find_conflicts().size());
    out[5] = codec ? 1 : 0;
    out[6] = static_cast<double>(t.mappings().size());
    return 7;
}
}

// ---- Stateful table ABI (UI-core integration: validated intents + undo) ----
#include "lumen/oscmap/oscmap_c.h"

#include <cstring>
#include <string>

struct lumen_oscmap_table {
    lumen::oscmap::MappingTable table;
    std::string error;
};

namespace {
using namespace lumen::oscmap;

bool copy_out(const std::string& s, char* out, int cap) {
    if (!out || cap <= 0) return false;
    const std::size_t n = std::min(s.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(out, s.data(), n);
    out[n] = '\0';
    return s.size() < static_cast<std::size_t>(cap);
}

const char* kind_name(ActionKind kind) {
    switch (kind) {
    case ActionKind::fader: return "fader";
    case ActionKind::go: return "go";
    case ActionKind::blackout: return "blackout";
    case ActionKind::preset: return "preset";
    }
    return "fader";
}
} // namespace

extern "C" {

lumen_oscmap_table* lumen_oscmap_create(void) {
    return new lumen_oscmap_table();
}

void lumen_oscmap_destroy(lumen_oscmap_table* table) { delete table; }

int lumen_oscmap_add(lumen_oscmap_table* table, const char* id,
                     const char* pattern, int kind, const char* target,
                     unsigned int index, double out_min, double out_max,
                     int curve) {
    if (!table || !id || !pattern || !target) return 0;
    if (kind < 0 || kind > 3 || curve < 0 || curve > 2) {
        table->error = "action kind or curve out of range";
        return 0;
    }
    Mapping m;
    m.id = id;
    m.address_pattern = pattern;
    m.action = {static_cast<ActionKind>(kind), target, index};
    m.argument_index = 0;
    m.scale.output_min = out_min;
    m.scale.output_max = out_max;
    m.scale.curve = static_cast<Curve>(curve);
    const Status st = table->table.add(std::move(m));
    table->error = st.error;
    return st.ok ? 1 : 0;
}

int lumen_oscmap_remove(lumen_oscmap_table* table, const char* id) {
    if (!table || !id) return 0;
    const Status st = table->table.remove(id);
    table->error = st.error;
    return st.ok ? 1 : 0;
}

int lumen_oscmap_count(const lumen_oscmap_table* table) {
    return table ? static_cast<int>(table->table.mappings().size()) : -1;
}

int lumen_oscmap_conflict_count(const lumen_oscmap_table* table) {
    return table ? static_cast<int>(table->table.find_conflicts().size()) : -1;
}

int lumen_oscmap_mapping_at(const lumen_oscmap_table* table, int i,
                            char* out, int cap) {
    if (!table || i < 0 ||
        i >= static_cast<int>(table->table.mappings().size()))
        return 0;
    const Mapping& m = table->table.mappings()[static_cast<std::size_t>(i)];
    const std::string line = m.id + "\t" + m.address_pattern + "\t" +
                             kind_name(m.action.kind) + "\t" + m.action.target +
                             "\t" + std::to_string(m.action.index);
    return copy_out(line, out, cap) ? 1 : 0;
}

int lumen_oscmap_encode(const lumen_oscmap_table* table, char* out, int cap) {
    if (!table) return 0;
    return copy_out(table->table.encode(), out, cap) ? 1 : 0;
}

int lumen_oscmap_decode(lumen_oscmap_table* table, const char* data) {
    if (!table || !data) return 0;
    MappingTable decoded;
    const Status st = MappingTable::decode(data, decoded);
    table->error = st.error;
    if (!st.ok) return 0;  // table untouched on failure
    table->table = std::move(decoded);
    return 1;
}

int lumen_oscmap_process(lumen_oscmap_table* table, const char* address,
                         double value, double* out_value,
                         char* intent_out, int cap) {
    if (!table || !address) return -2;
    OscMessage msg;
    msg.address = address;
    msg.arguments = {static_cast<float>(value)};
    const DispatchResult d = table->table.process(msg);
    if (!d.valid_message) {
        table->error = d.error;
        return -2;
    }
    if (!d.conflicts.empty()) {
        std::string ids;
        for (const auto& id : d.conflicts) ids += (ids.empty() ? "" : ",") + id;
        copy_out(ids, intent_out, cap);
        table->error = "conflicting mappings: " + ids;
        return -1;
    }
    if (d.actions.empty()) {
        table->error = d.rejected.empty() ? "no mapping matched"
                                          : "rejected: " + d.rejected.front();
        return 0;
    }
    const ActionIntent& a = d.actions.front();
    if (out_value) *out_value = a.value;
    copy_out(a.mapping_id + "\t" + kind_name(a.action.kind) + "\t" +
                 a.action.target + "\t" + std::to_string(a.action.index),
             intent_out, cap);
    table->error.clear();
    return 1;
}

const char* lumen_oscmap_last_error(const lumen_oscmap_table* table) {
    return table ? table->error.c_str() : "no table";
}

} // extern "C"
