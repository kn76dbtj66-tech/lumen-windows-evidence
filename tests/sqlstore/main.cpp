#include "lumen/sqlstore/sqlstore.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

using namespace lumen::sqlstore;

Schema sample_schema()
{
    return Schema{
        3,
        {Table{"fixture",
               {Column{"id", ColumnType::Integer, false, true, true},
                Column{"name", ColumnType::Text, true, false, false}}}}};
}

} // namespace

int main()
{
    const Schema schema = sample_schema();
    CHECK(validate_schema(schema));

    std::string encoded;
    CHECK(encode_schema(schema, encoded));
    CHECK(!encoded.empty());

    Schema decoded;
    CHECK(decode_schema(encoded, decoded));
    CHECK(decoded == schema);

    Schema unchanged = schema;
    const std::string invalid_encoding = encoded + "EXTRA\n";
    CHECK(!decode_schema(invalid_encoding, unchanged));
    CHECK(unchanged == schema);

    Schema invalid_schema = schema;
    invalid_schema.tables[0].name = "bad-name";
    CHECK(!validate_schema(invalid_schema));
    CHECK(!encode_schema(invalid_schema, encoded));

    TableRegistry registry;
    CHECK(registry.add(schema.tables[0]));
    CHECK(registry.find("fixture") != nullptr);
    CHECK(registry.find("missing") == nullptr);
    CHECK(!registry.add(schema.tables[0]));

    Schema version_two = schema;
    version_two.version = 2;
    const std::vector<Migration> migrations{
        Migration{1, 2, version_two},
        Migration{2, 3, schema}};
    std::vector<Migration> plan;
    CHECK(plan_migrations(1, 3, migrations, plan));
    CHECK(plan.size() == 2);
    CHECK(plan[0].to_version == 2);
    CHECK(plan[1].to_version == 3);
    CHECK(plan_migrations(3, 3, migrations, plan));
    CHECK(plan.empty());

    const std::vector<Migration> ambiguous{
        Migration{1, 2, version_two},
        Migration{1, 3, schema}};
    CHECK(!plan_migrations(1, 3, ambiguous, plan));
    CHECK(!plan_migrations(3, 2, migrations, plan));

    TransactionJournal journal;
    const std::uint64_t first = journal.begin();
    CHECK(first == 1);
    CHECK(journal.append(first, "set-level"));
    CHECK(journal.commit(first));
    CHECK(!journal.rollback(first));

    const std::uint64_t second = journal.begin();
    CHECK(second == 2);
    CHECK(journal.rollback(second));
    CHECK(journal.entries().size() == 2);
    CHECK(journal.entries()[0].state == TransactionState::Committed);
    CHECK(journal.entries()[1].state == TransactionState::RolledBack);
    CHECK(!journal.append(second, "late-intent"));

    QueryPlan select;
    select.kind = QueryKind::Select;
    select.table = "fixture";
    select.columns = {"name"};
    select.filters.push_back(
        QueryFilter{"id", Comparison::Equal, std::uint32_t{0}});
    select.order_by.push_back(SortKey{"name", true});
    select.limit = 25;
    CHECK(validate_query_plan(select, registry));

    QueryPlan missing_parameter = select;
    missing_parameter.filters[0].parameter_index.reset();
    CHECK(!validate_query_plan(missing_parameter, registry));

    QueryPlan update;
    update.kind = QueryKind::Update;
    update.table = "fixture";
    update.columns = {"name"};
    CHECK(!validate_query_plan(update, registry));
    update.filters.push_back(
        QueryFilter{"id", Comparison::Equal, std::uint32_t{0}});
    CHECK(validate_query_plan(update, registry));

    QueryPlan delete_query;
    delete_query.kind = QueryKind::Delete;
    delete_query.table = "fixture";
    delete_query.filters.push_back(
        QueryFilter{"id", Comparison::IsNull, std::nullopt});
    CHECK(validate_query_plan(delete_query, registry));

    QueryPlan insert;
    insert.kind = QueryKind::Insert;
    insert.table = "fixture";
    insert.columns = {"id", "name"};
    CHECK(validate_query_plan(insert, registry));

    CHECK(check_integrity(schema, registry, journal).ok());
    TableRegistry empty_registry;
    CHECK(!check_integrity(schema, empty_registry, journal).ok());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
