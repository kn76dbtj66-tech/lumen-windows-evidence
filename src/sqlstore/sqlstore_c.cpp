#include "lumen/sqlstore/sqlstore_c.h"
#include "lumen/sqlstore/sqlstore.hpp"
#include <string>
#include <vector>
int lumen_sqlstore_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::sqlstore;
    Schema schema; schema.version = 3;
    Table cues; cues.name = "cues";
    cues.columns = {{"id", ColumnType::Integer, false, true, true}, {"name", ColumnType::Text, false, false, false}, {"fade_ms", ColumnType::Integer, true, false, false}};
    Table fixtures; fixtures.name = "fixtures";
    fixtures.columns = {{"id", ColumnType::Integer, false, true, true}, {"address", ColumnType::Integer, false, false, false}};
    schema.tables = {cues, fixtures};
    TableRegistry registry; std::string err;
    for (auto& t : schema.tables) registry.add(t, &err);
    std::vector<Migration> migrations;
    for (std::uint32_t v = 1; v < 3; ++v) { Migration m; m.from_version = v; m.to_version = v + 1; m.target_schema = schema; m.target_schema.version = v + 1; migrations.push_back(m); }
    std::vector<Migration> plan; plan_migrations(1, 3, migrations, plan, &err);
    TransactionJournal journal; auto tx = journal.begin(); journal.append(tx, "insert cue", &err); journal.commit(tx, &err);
    auto integrity = check_integrity(schema, registry, journal);
    std::string encoded; encode_schema(schema, encoded, &err);
    QueryPlan query; query.table = "cues"; query.columns = {"id", "name"}; query.limit = 100;
    bool query_ok = validate_query_plan(query, registry, &err);
    int columns = 0; for (auto& t : schema.tables) columns += static_cast<int>(t.columns.size());
    out[0] = static_cast<double>(schema.tables.size());
    out[1] = columns;
    out[2] = static_cast<double>(plan.size());
    out[3] = static_cast<double>(journal.entries().size());
    out[4] = integrity.ok() ? 1.0 : 0.0;
    out[5] = static_cast<double>(encoded.size());
    out[6] = query_ok ? 1.0 : 0.0;
    return 7;
}
